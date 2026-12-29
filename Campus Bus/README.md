# Bus Route Management System

This showcase runs the project’s C17 routing, booking, and undo code in the browser. The interface uses plain HTML, CSS, and JavaScript. Sample data and changes stay in memory for the current page session.

**Dispatch demo** is the default network and has four buses approaching from different directions. **Campus Ring** has six buses and 26 roads, **Extended campus** has five bus routes, and **Small campus** loads the original two buses. Switching networks or selecting **Reset** starts a fresh run of the selected network.

Click a road line to close or reopen it. Click a numbered bus marker to disable or enable the bus. With the map focused, use Left and Right to choose a road and Enter to toggle it. The heap explorer shows the actual heap trees after each Dijkstra operation for the affected road’s endpoints or for a path you choose in the route tools.

## Presentation walkthrough

Start with **Dispatch demo** and click **Reset**.

1. **Shortest path.** Find the fastest path from **Library** to **Campus**. The direct road takes **7 minutes**. In the heap explorer, **Jump to key decrease** shows that going through Market improves the tentative time to Junction from **9 to 5 minutes**.
2. **Detour.** Close the **Library → Campus** road on the map. Buses 1, 2, and 3 keep their Library pickup and reroute through Market and Junction. The Library-to-Campus leg takes **9 minutes**, and all 11 existing bookings stay in place.
3. **Breakdown, priority, and capacity.** Click **Bus 1** at West Depot to disable it. Buses 2 and 3 each have one free seat. Isha moves to Bus 2 and Leena moves to Bus 3. Ravi and Maya join the standard waiting list. Bus 4 serves Tech Park and is full. Use **Show riders** to compare the rosters and **Find student by ID** with **403** to locate Isha.
4. **Return to service.** Click **Bus 1** again. Ravi and Maya receive seats on Bus 1. Isha and Leena keep their new bookings. Click **Undo** to show how the system restores the previous bus and rider assignments.
5. **Unreachable pickup.** Click **Reset**, then close **West Depot → Library**. This is Bus 1’s only departure road, so Bus 1 is blocked and the same two-seat recovery runs. Reopen the road to restore service and seat the waiting Library riders.
6. **New requests.** Request seat **412** from **Tech Park** using a sample name. The rider enters the waiting list because Bus 4 is full. Try another request from **Library** after the road reopens to show a successful booking.

## Run locally

Double-click `run-local.bat`, or run this command from the `Campus Bus` folder.

```powershell
py -3 -m http.server 8765 --bind 127.0.0.1 --directory dist
```

Open [the local showcase](http://127.0.0.1:8765/). The browser loads the included `campus.wasm` from the same server.

## Host the website

Publish the contents of `dist/` as a static website. It contains `index.html`, the frontend assets, and the precompiled `campus.wasm`. Keep the files together so the browser can load the engine using its relative URL.

## Rebuild the C engine

From the `Campus Bus` folder with Zig 0.15.2 available, run:

```powershell
zig cc -target wasm32-wasi -mexec-model=reactor -std=c17 -DNDEBUG -Oz -s -I src src/bridge.c src/campus.c src/routing.c src/fib_heap.c -o dist/campus.wasm
```

`bridge.c` exposes the C engine and its heap trace. The browser renders the simulation, with the compiled module running directly in WebAssembly.
