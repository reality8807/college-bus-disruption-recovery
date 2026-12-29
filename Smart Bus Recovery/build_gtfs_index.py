#!/usr/bin/env python3
"""Build the browser's compact stop/trip index from Bengaluru GTFS Schedule."""

import csv
import gzip
import json
import sys
import zipfile
from collections import defaultdict
from pathlib import Path


def rows(archive, name):
    with archive.open(name) as raw:
        yield from csv.DictReader((line.decode("utf-8-sig") for line in raw))


def seconds(value):
    if not value:
        return -1
    hours, minutes, secs = map(int, value.split(":"))
    return hours * 3600 + minutes * 60 + secs


def main():
    source = Path(sys.argv[1] if len(sys.argv) > 1 else "bengaluru-gtfs.zip")
    target = Path(sys.argv[2] if len(sys.argv) > 2 else "transit-index.json")
    with zipfile.ZipFile(source) as archive:
        stops = []
        stop_index = {}
        for stop in rows(archive, "stops.txt"):
            try:
                lat, lon = float(stop["stop_lat"]), float(stop["stop_lon"])
            except (ValueError, KeyError):
                continue
            if not (-90 <= lat <= 90 and -180 <= lon <= 180):
                continue
            stop_index[stop["stop_id"]] = len(stops)
            stops.append([stop["stop_id"], stop["stop_name"], lat, lon, stop.get("parent_station", "")])

        routes = {}
        for route in rows(archive, "routes.txt"):
            routes[route["route_id"]] = [route.get("route_short_name", ""), route.get("route_long_name", "")]

        trips = {}
        for trip in rows(archive, "trips.txt"):
            trips[trip["trip_id"]] = [
                trip["route_id"], trip["service_id"], trip.get("direction_id", ""),
                trip.get("trip_headsign", "")
            ]

        sequences = defaultdict(list)
        for stop_time in rows(archive, "stop_times.txt"):
            stop_number = stop_index.get(stop_time.get("stop_id", ""))
            trip_id = stop_time.get("trip_id", "")
            if stop_number is None or trip_id not in trips:
                continue
            try:
                sequence = int(stop_time.get("stop_sequence", ""))
            except ValueError:
                continue
            sequences[trip_id].append([
                sequence, stop_number, seconds(stop_time.get("arrival_time", "")),
                seconds(stop_time.get("departure_time", ""))
            ])

        packed_trips = []
        for trip_id, sequence in sequences.items():
            route_id, service_id, direction, headsign = trips[trip_id]
            sequence.sort(key=lambda row: row[0])
            packed_trips.append([
                trip_id, route_id, service_id, direction, headsign,
                [row[1] for row in sequence], [row[0] for row in sequence],
                [row[2] for row in sequence], [row[3] for row in sequence]
            ])

        calendars = []
        try:
            for calendar in rows(archive, "calendar.txt"):
                calendars.append([
                    calendar["service_id"], calendar["start_date"], calendar["end_date"],
                    *[int(calendar[day]) for day in ("monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday")]
                ])
        except KeyError:
            pass

        exceptions = []
        if "calendar_dates.txt" in archive.namelist():
            for exception in rows(archive, "calendar_dates.txt"):
                exceptions.append([exception["service_id"], exception["date"], int(exception["exception_type"])])

    document = {
        "version": 1,
        "timezone": "Asia/Kolkata",
        "stops": stops,
        "routes": [[route_id, *names] for route_id, names in routes.items()],
        "trips": packed_trips,
        "calendar": calendars,
        "exceptions": exceptions,
    }
    target.write_text(json.dumps(document, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    print(f"Wrote {target}: {len(stops)} stops, {len(routes)} routes, {len(packed_trips)} trips, {target.stat().st_size:,} bytes")
    map_target = target.with_name("stops-map.json.gz")
    with map_target.open("wb") as raw:
        with gzip.GzipFile(fileobj=raw, mode="wb", compresslevel=9, mtime=0) as compressed:
            compressed.write(json.dumps(stops, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))
    print(f"Wrote {map_target}: {len(stops)} mapped stops, {map_target.stat().st_size:,} compressed bytes")


if __name__ == "__main__":
    main()
