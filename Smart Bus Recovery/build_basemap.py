"""Build a compact street map from the local Bengaluru OSM extract."""

import gzip
import json
import sys
from pathlib import Path


ROAD_CLASSES = (
    {"motorway", "trunk", "primary", "motorway_link", "trunk_link", "primary_link"},
    {"secondary", "tertiary", "secondary_link", "tertiary_link"},
    {"residential", "unclassified", "living_street", "road"},
    {"service", "pedestrian", "footway", "cycleway", "path", "steps", "track"},
)


def main(source, output):
    elements = json.loads(source.read_bytes())["elements"]
    nodes = {
        item["id"]: [round(item[key] * 100_000) for key in ("lat", "lon")]
        for item in elements if item["type"] == "node"
    }
    classes = {name: level for level, names in enumerate(ROAD_CLASSES) for name in names}
    lines = []
    for item in elements:
        level = classes.get(item.get("tags", {}).get("highway"))
        if item["type"] != "way" or level is None:
            continue
        # Short chunks keep each line's spatial index footprint small.
        points = [nodes.get(ref) for ref in item["nodes"]]
        chunk = []
        for point in points + [None]:
            if point is None or len(chunk) == 17:
                if len(chunk) >= 2:
                    lines.append([level, *[value for pair in chunk for value in pair]])
                chunk = chunk[-1:] if point is not None else []
            if point is not None and (not chunk or point != chunk[-1]):
                chunk.append(point)
    encoded = json.dumps(lines, separators=(",", ":")).encode()
    output.write_bytes(gzip.compress(encoded, compresslevel=6, mtime=0))
    print(f"{len(lines):,} road lines, {output.stat().st_size:,} bytes")


if __name__ == "__main__":
    main(*(Path(argument) for argument in sys.argv[1:]))
