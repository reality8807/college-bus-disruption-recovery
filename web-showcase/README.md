# Campus Bus Dispatch Lab

This showcase runs the project’s C17 routing, booking, and undo code in the browser. The interface uses plain HTML, CSS, and JavaScript. Sample data and changes stay in memory for the current page session.

**Extended campus** starts with 5 bus routes, 13 stops, 20 directed roads, and 23 student requests. Each bus has two scheduled pickups. **Quick demo** loads the original two buses and three students. Both examples come from the C engine. Switching examples or selecting **Reset** starts a fresh run of the selected network.

## Run locally

From the repository root, serve the included web files over HTTP.

```powershell
python -m http.server 8765 --bind 127.0.0.1 --directory web-showcase/dist
```

Open [the local showcase](http://127.0.0.1:8765/). The browser loads the included `campus.wasm` from the same server.

## Rebuild the C engine

From the repository root with Zig 0.15.2 available, run:

```powershell
zig cc -target wasm32-wasi -mexec-model=reactor -std=c17 -DNDEBUG -Oz -s -I . web-showcase/bridge.c campus.c routing.c fib_heap.c -o web-showcase/dist/campus.wasm
```

`bridge.c` exposes a small interface to the existing C engine. The browser renders the resulting state and runs the demo timer. The compiled module needs no server process or WASI host functions at runtime.
