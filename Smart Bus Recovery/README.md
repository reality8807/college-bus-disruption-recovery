# BMTC Live Disruption Recovery Prototype

A separate website prototype for exploring passenger options when a BMTC bus is simulated as broken down. The passenger enters a destination bus stop; the system compares walking with currently available scheduled bus trips and returns a walk-only, direct-bus, or one-transfer option. The fastest choice is marked, including walking when it is quicker than riding.

## Two-layer route engine

The decision engine is written in C17 and compiled to WebAssembly. The browser handles the map, BMTC feed requests, GTFS parsing, and user interface. It normalizes street and timetable data and passes it to C; route search and ETA comparison run in C.

1. **Street layer:** A directed adjacency-list graph derived from OpenStreetMap roads and footways. Edges have length, access flags, and a rough bus speed. C runs bounded Dijkstra with the project Fibonacci min-heap to find nearby boarding stops; target-directed A* calculates the walk-only path to the destination. This layer also has separate bus-speed weights and road-closure flags for detour calculations.
2. **Transit layer:** GTFS trips become time-ordered stop-to-stop connections. C uses a Connection Scan Algorithm to find the earliest direct or one-transfer bus arrival after accounting for walking to the first stop. GTFS parent stations are used to permit same-station transfers. Live trip updates are used when present; otherwise the published timetable supplies times.

Walking is always considered as a complete journey, not just a pre-bus access leg. Options are sorted by estimated total arrival time, so the interface does not force passengers to take a bus.

Transit results also use a practical travel-time filter: a bus journey must arrive within 1.5 times the walk-only time (with 15 minutes of tolerance for walking access and waiting), and can never exceed four hours. If a walk-only path is unavailable, the four-hour absolute limit still applies. This prevents implausible timetable matches many hours in the future from being presented as recovery suggestions.

The recovery search bounds its boarding-stop Dijkstra to the 25-minute access radius used by the assignment policy, and uses target-directed A* for the walk-only destination option. This avoids exploring the entire Bengaluru graph just to find nearby boarding stops. The timetable index is grouped by service so each query iterates only trips active for the current service date.

### Repeatable incident flow

Select `SIM-KBS-314` near Kempegowda Bus Station (Majestic), then choose **Break down selected bus**. The app prefills Indiranagara Metro Station and begins loading the C engine and timetable as soon as the bus is selected. Search uses the device's current time, Bengaluru service dates, and the bundled BMTC timetable. If there is no practical scheduled bus for this sample trip, the app shows a labelled simulated departure aligned to the time of the search. All recovery arrival times are shown in IST.

### Current model and limits

- The included street graph covers Bengaluru city and surrounding approaches (actual OSM node extent: about 12.756–13.219 latitude, 77.406–77.874 longitude). It now supports walking access and walk-only routing across the city-scale graph; a location outside this extent may not produce a walking route.
- Startup opens around Majestic and requests browser location permission; if location is unavailable or declined, it stays around Majestic. Live bus markers are created only for buses inside the current viewport, with a 100-marker cap. The simulated fleet has a separate visibility checkbox. Stop locations use a spatial grid, and visible stops are grouped until the map is zoomed in. The street graph and timetable start loading when the repeatable incident vehicle is selected or when a user requests recovery options.
- Street edge travel time is a model: walking assumes 1.2 m/s, and bus speeds are estimated from OSM road class or `maxspeed`. It is not a live traffic forecast.
- Transit options are limited to direct journeys and one transfer. Transfer walking between different stops is not modeled; transfers are allowed at the same GTFS parent station.
- GTFS route shape geometry is not matched to street edges yet. The map draws recovery bus legs through the timetable's stop sequence.
- Live position and trip-update data come from an unofficial third-party mirror. A scheduled trip is not proof that a specific bus is nearby, running, or has seats. Passenger crowding, capacity, fares, accessibility, and operator dispatch are not modeled.
- **Low data (local)** is the default. It draws Bengaluru streets from the bundled 5.4 MB map file. After that file loads from the local server, dragging makes no map image requests over the internet. **Detailed online** overlays OpenStreetMap tiles. The bundled map shows through where the online tiles are still loading. OSM attribution appears in both modes.
- The browser map requests only the tiles in the visible viewport from the exact `https://tile.openstreetmap.org/{z}/{x}/{y}.png` endpoint, sends a normal referer, and leaves tile caching to the browser. It does not prefetch city tiles. Follow the [OpenStreetMap tile usage policy](https://operations.osmfoundation.org/policies/tiles/) if changing the map layer or deploying the site.

## Run the website locally

1. Double-click `run-local.bat` inside the `Smart Bus Recovery` folder. It starts the server from the folder containing the website files.
2. Open <http://127.0.0.1:8766/> in a current browser. Keep the server window open while using the site. Press `Ctrl+C` in that window to stop it.

Alternatively, open PowerShell in the `Smart Bus Recovery` folder and run:

```powershell
py -3 -m http.server 8766 --bind 127.0.0.1
```

If port 8766 is already in use, run the PowerShell command with `8767` and open <http://127.0.0.1:8767/>.

Python 3 is required. Live BMTC positions and the optional online OpenStreetMap layer need an internet connection. Leaflet, the low-data basemap, the compiled C engine and the routing datasets are included. Running the website does not require a C compiler or map API key. Location access is optional. If declined, the map opens around Majestic.

**Do not open `index.html` by double-clicking it.** Use the launcher or the PowerShell command above so the site has an HTTP origin and the browser can send the referrer required by OpenStreetMap. If tiles still show an access-block notice, check that browser privacy settings or extensions are not removing the `Referer` header. OSM may distinguish a `Referer is required` error from a general policy block; share the exact message if it persists.

## Rebuild the C WebAssembly engine

Install Zig (the tested build used Zig 0.15.2) and run from this directory:

```powershell
zig cc -target wasm32-wasi -mexec-model=reactor -std=c17 -O2 -DNDEBUG '-Wl,--export-memory' bmtc_bridge.c bmtc_engine.c fib_heap.c -lm -o bmtc-engine.wasm
```

`bmtc_bridge.c` exports a small C ABI for loading graph and stop data, querying route options, and returning the chosen walking path. The Fibonacci heap implementation is included in this folder so the prototype source can be rebuilt independently.

## Rebuild source data

The website uses `transit-index.json.gz`, its lightweight `stops-map.json.gz` sidecar, the packed C street graph `street-network.bin.gz`, and the local basemap. Refresh the GTFS data using:

```powershell
Invoke-WebRequest https://maps.reclaim.city/gtfs/bengaluru.zip -OutFile bengaluru-gtfs.zip
python build_gtfs_index.py bengaluru-gtfs.zip transit-index.json
python -c "import gzip,shutil; f=open('transit-index.json','rb'); g=gzip.open('transit-index.json.gz','wb',compresslevel=9); shutil.copyfileobj(f,g); g.close(); f.close()"
Remove-Item bengaluru-gtfs.zip,transit-index.json
```

`build_gtfs_index.py` also writes `stops-map.json.gz`, which lets the map show stops without downloading/parsing all timetable trips at startup.

The Bengaluru street graph was created from an Overpass OpenStreetMap extract. The raw extract is intentionally ignored by Git because it is large; the generated `street-network.json.gz` is included. To rebuild from a fresh extract, use an Overpass query covering a broad Bengaluru bounding box (the current extract was requested for 12.82–13.18 N, 77.44–77.82 E; OSM returns the complete geometry of intersecting road ways), save the response as `bengaluru-city-osm.json`, then run:

```powershell
python build_street_graph.py bengaluru-city-osm.json street-network.json.gz
python pack_street_graph.py street-network.json.gz street-network.bin.gz
```

The graph builder keeps walkable street edges, applies one-way/access tags, derives coverage bounds from the output nodes, and writes separate walk and bus mode flags. It also emits `road-segments.json.gz`, retaining the OSM way/segment and directed graph edge IDs needed for precise interactive road closures. Bus speed is a configurable road-class estimate. The source extract is around 110 MB and can be kept locally.

The website loads `street-network.bin.gz` directly into the C bridge's integer layout. Rebuild it with the same JSON export that produced `road-segments.json.gz` so the directed edge IDs match.

## Data and algorithm references

- [Bengaluru GTFS Realtime feed listing and usage notes](https://github.com/reclaimchennai/India_GTFS)
- [Bengaluru static GTFS route catalogue](https://maps.reclaim.city/gtfs/bengaluru.zip)
- [GTFS Realtime specification](https://gtfs.org/documentation/realtime/reference/)
- [BMTC stop-name data source](https://github.com/Vonter/bmtc-gtfs/tree/main/csv)
- [Connection Scan Algorithm paper](https://i11www.iti.kit.edu/extra/publications/dpsw-isftr-13.pdf)
- [OpenStreetMap tile usage policy](https://operations.osmfoundation.org/policies/tiles/)
- [OpenStreetMap attribution and licence](https://www.openstreetmap.org/copyright)
