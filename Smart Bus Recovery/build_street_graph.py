#!/usr/bin/env python3
"""Convert a Bengaluru-wide Overpass OSM extract to the directed street graph."""

import gzip
import json
import math
import sys
from collections import defaultdict
from pathlib import Path


WALK = 1
BUS = 2
BUS_SPEED_KMH = {
    "motorway": 45, "trunk": 35, "primary": 28, "secondary": 24,
    "tertiary": 20, "unclassified": 18, "residential": 15,
    "living_street": 8, "service": 10, "track": 8,
}
WALKABLE = set(BUS_SPEED_KMH) | {"footway", "path", "pedestrian", "steps", "cycleway", "bridleway"}


def haversine(a, b):
    lat1, lon1 = map(math.radians, a)
    lat2, lon2 = map(math.radians, b)
    dlat, dlon = lat2 - lat1, lon2 - lon1
    q = math.sin(dlat / 2) ** 2 + math.cos(lat1) * math.cos(lat2) * math.sin(dlon / 2) ** 2
    return 6371000 * 2 * math.atan2(math.sqrt(q), math.sqrt(1 - q))


def main():
    source = Path(sys.argv[1] if len(sys.argv) > 1 else "bengaluru-central-osm.json")
    target = Path(sys.argv[2] if len(sys.argv) > 2 else "street-network.json.gz")
    document = json.loads(source.read_text(encoding="utf-8-sig"))
    nodes = {item["id"]: [item["lat"], item["lon"]] for item in document["elements"] if item["type"] == "node"}
    selected = {}
    ways = []
    for item in document["elements"]:
        if item["type"] != "way":
            continue
        tags = item.get("tags", {})
        highway = tags.get("highway", "")
        if highway not in WALKABLE:
            continue
        access = tags.get("access", "")
        foot_access = tags.get("foot", "")
        bus_access = tags.get("bus", tags.get("access:bus", ""))
        walk_ok = foot_access not in {"no", "private"} and not (access in {"no", "private"} and foot_access != "yes")
        bus_ok = highway in BUS_SPEED_KMH and bus_access not in {"no", "private"} and access not in {"no", "private"} and tags.get("motor_vehicle") != "no"
        flags = (WALK if walk_ok else 0) | (BUS if bus_ok else 0)
        if not flags:
            continue
        refs = [ref for ref in item.get("nodes", []) if ref in nodes]
        if len(refs) < 2:
            continue
        for ref in refs:
            selected[ref] = nodes[ref]
        speed = BUS_SPEED_KMH.get(highway, 0)
        if tags.get("maxspeed", "").split(" ")[0].isdigit():
            speed = min(80, max(5, int(tags["maxspeed"].split(" ")[0])))
        one_way = tags.get("oneway") in {"yes", "1", "true"} or highway == "motorway"
        reverse_only = tags.get("oneway") == "-1"
        foot_one_way = tags.get("oneway:foot") in {"yes", "1", "true"}
        foot_reverse = tags.get("oneway:foot") == "-1"
        ways.append((len(ways), refs, flags, speed, one_way, reverse_only, foot_one_way, foot_reverse))

    ids = list(selected)
    index = {node_id: i for i, node_id in enumerate(ids)}
    packed_nodes = [selected[node_id] for node_id in ids]
    edges = []
    bus_segments = []
    for way_index, refs, flags, speed, one_way, reverse_only, foot_one_way, foot_reverse in ways:
        for segment_index, (a_id, b_id) in enumerate(zip(refs, refs[1:])):
            a, b = index[a_id], index[b_id]
            distance = max(1, round(haversine(selected[a_id], selected[b_id])))
            # Direction bits: 1 walking, 2 bus; speed is an OSM road-class estimate.
            forward, reverse = 0, 0
            if flags & WALK:
                if foot_reverse:
                    reverse |= WALK
                else:
                    forward |= WALK
                if not foot_one_way and not foot_reverse:
                    reverse |= WALK
            if flags & BUS:
                if reverse_only:
                    reverse |= BUS
                else:
                    forward |= BUS
                if not one_way and not reverse_only:
                    reverse |= BUS
            forward_edge = len(edges) if forward else -1
            if forward:
                edges.append([a, b, distance, speed, forward, way_index, segment_index])
            reverse_edge = len(edges) if reverse else -1
            if reverse:
                edges.append([b, a, distance, speed, reverse, way_index, segment_index])
            if flags & BUS:
                bus_segments.append([way_index, segment_index, a, b, forward_edge, reverse_edge])

    # Store the actual graph extent so the UI/engine can identify coverage rather
    # than advertising the old central-Bengaluru demo rectangle.
    bounds = [
        min(point[0] for point in packed_nodes),
        min(point[1] for point in packed_nodes),
        max(point[0] for point in packed_nodes),
        max(point[1] for point in packed_nodes),
    ]
    result = {"version": 2, "bounds": bounds, "nodes": packed_nodes, "edges": edges}
    target.parent.mkdir(parents=True, exist_ok=True)
    with target.open("wb") as raw:
        with gzip.GzipFile(fileobj=raw, mode="wb", compresslevel=9, mtime=0) as compressed:
            compressed.write(json.dumps(result, separators=(",", ":")).encode())
    cell_size = 0.001
    road_cells = defaultdict(list)
    for segment_index, row in enumerate(bus_segments):
        _, _, a, b, _, _ = row
        a_lat, a_lon = packed_nodes[a]
        b_lat, b_lon = packed_nodes[b]
        min_y, max_y = sorted((math.floor(a_lat / cell_size), math.floor(b_lat / cell_size)))
        min_x, max_x = sorted((math.floor(a_lon / cell_size), math.floor(b_lon / cell_size)))
        for y_cell in range(min_y, max_y + 1):
            for x_cell in range(min_x, max_x + 1):
                road_cells[f"{x_cell}:{y_cell}"].append(segment_index)
    segment_target = target.with_name("road-segments.json.gz")
    segment_index = {"version": 1, "cell_size": cell_size, "segments": bus_segments, "grid": road_cells}
    with segment_target.open("wb") as raw:
        with gzip.GzipFile(fileobj=raw, mode="wb", compresslevel=9, mtime=0) as compressed:
            compressed.write(json.dumps(segment_index, separators=(",", ":")).encode())
    print(f"Wrote {target}: {len(packed_nodes):,} road nodes, {len(edges):,} directed edges, {target.stat().st_size:,} compressed bytes")
    print(f"Wrote {segment_target}: {len(bus_segments):,} bus road segments")


if __name__ == "__main__":
    main()
