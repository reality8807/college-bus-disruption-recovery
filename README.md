# College Bus Disruption Recovery

A campus bus simulator with an interactive website and a Windows terminal dashboard. When a road closes, the C17 engine reroutes buses through their scheduled pickups. If a bus is cancelled or loses access to a required stop, the engine tries to rebook displaced students and shows who still needs a seat.

## Launch the website locally

1. Clone the repository and open its root folder in a terminal. If you already have a clone, run `git pull` and start at step 2.

   ```powershell
   git clone https://github.com/reality8807/college-bus-disruption-recovery.git
   cd college-bus-disruption-recovery
   ```

2. With Python 3 installed, start the local HTTP server from the repository root.

   ```powershell
   python -m http.server 8765 --bind 127.0.0.1 --directory web-showcase/dist
   ```

   On Windows, use `py -3` in place of `python` if you use the Python launcher. On macOS or Linux, use `python3` if that is your Python 3 command.

3. Open [http://127.0.0.1:8765/](http://127.0.0.1:8765/) in your browser. Click **Open simulator**, then **Run timed demo** to watch a road closure and a bus cancellation.
4. Press **Ctrl+C** in the server terminal when you’re done.

The repository includes the compiled WebAssembly engine. The browser loads it over HTTP from the local server. **Extended campus** starts with 5 bus routes, 13 stops, 20 directed roads, and 23 student requests. Select **Quick demo** under **Sample network** for the original two-bus scenario. Use the site’s **Feature guide** to learn what each control does. [Feature walkthrough](FEATURES.md) · [WebAssembly build instructions](web-showcase/README.md)

## Build and run the terminal app

From this folder in Windows PowerShell, launch the live dashboard with:

```powershell
.\campus-bus-live.exe --live
```

Run `.\campus-bus-live.exe` for the numbered menu or to pipe in a sequence of choices.

To build the application and run the C tests with GCC:

```powershell
gcc -std=c17 -Wall -Wextra -Wpedantic -O2 main.c live.c campus.c routing.c fib_heap.c -o campus-bus-live.exe
gcc -std=c17 -Wall -Wextra -Wpedantic -O2 tests.c campus.c routing.c fib_heap.c -o campus-bus-tests.exe
.\campus-bus-tests.exe
```

Clang or `zig cc` can take the same compiler arguments. The routing, bookings, and numbered menu use the C standard library. The live dashboard uses Windows console APIs and needs an interactive terminal.

## Live demonstration

1. Type `demo` and press Enter. It schedules road 1 to close after five seconds and Bus 1 to be cancelled after twelve seconds.
2. Start typing `find 103` and wait before pressing Enter. The routes, seat counts, waiting totals, and incident activity update above the command. When you submit it, the lookup still shows Mira on Bus 2.
3. Use `waiting` to see who is queued and `undo` twice to restore the original route and bookings. Use `stop` to cancel pending demo events or `reset` to restore the initial fixture.

Type `help` for commands. `roads` and `stops` show the IDs for `close ID`, `route FROM TO`, and `book ID STOP P|S NAME`. Arrow keys move the insertion point, Escape clears the command, and `quit` or Ctrl+C returns to the shell. Live command entry accepts printable ASCII. A terminal of at least 80 columns by 24 rows shows the demo in full.

The countdown uses simulated incidents. Bus positions and arrivals are outside the simulation.

## Numbered menu demonstration

1. Select **1** to show both routes. Bus 1 starts with Sam and Priya in two seats. Bus 2 has Mira and one spare seat.
2. Select **5**, then road **1**, to close Library → Campus. The Library-to-Campus leg changes from four minutes to five via Market and Junction. Both buses still pick up at the Library. The heap trace shows Junction’s tentative time dropping from six to three minutes, measured from the start of that leg.
3. Select **6**, then bus **1**, to cancel Bus 1. Priya gets Bus 2’s spare seat because her request has priority. Sam goes on the waiting list, and Mira keeps her seat. Select **2** to see the waiting list or **4** and student ID **103** to verify Mira’s booking.
4. Select **7** twice. The first undo restores Bus 1 and its bookings with the detour still in effect. The second reopens the road and restores the original paths. Select **8** at any point to reset the demo.

For an example where a road closure itself displaces riders, reset and close road **2**. Bus 1 can no longer reach the Library from West Depot, so seat recovery runs even though the bus was never explicitly cancelled.

## Data structures and algorithms

| Structure | Application |
| --- | --- |
| Directed adjacency-list graph | Each road has a travel time and a closure flag. Adjacency lists link road indices so Dijkstra visits only the roads leaving the current stop. |
| Fibonacci min-heap | Holds tentative distances with one node per discovered stop. Minimum extraction consolidates roots of equal degree. Decreasing a key can cut a child from its parent and trigger cascading cuts. |
| Two FIFO queues | Keep priority and standard requests in original request order within each lane, including riders displaced by an incident. |
| Open-addressed hash table | Maps a student ID to an array position with linear probing for collisions. |
| Stack of state snapshots | Restores road closures, bus routes, assignments, queues, and the ID index together. It keeps the 16 most recent successful changes. |

Dijkstra computes the shortest open path for each leg between required stops. With the Fibonacci heap, insertion and decrease-key take amortized constant time and minimum extraction takes amortized logarithmic time. One routing run therefore takes `O(E + V log V)` amortized time. The terminal counts heap operations across the route runs so the demo shows the actual key updates. [Fredman and Tarjan, *Fibonacci Heaps and Their Uses in Improved Network Optimization Algorithms*](https://www.eecs.tufts.edu/~aloupis/comp260/lectures/fredman-tarjan-1987.pdf)

Seat recovery uses a greedy policy. It processes priority before standard, preserves existing reservations on usable buses, and assigns each waiting rider to the eligible bus with the shortest remaining ride. Equal times favor the smaller bus ID. This can leave a seat unused across the fleet. For example, if the first rider can take either bus and the next rider can take only the faster bus, assigning the first rider to the faster bus can leave the next rider waiting.

## Contribution and scope

The project brings road rerouting and capacity-aware passenger rebooking together in one explainable campus incident workflow. Related transit research models passenger redirection at larger scales. This demo uses a small, deterministic campus map and shows the outcome of each rule directly. [Related research on transit disruptions](https://arxiv.org/abs/2201.01437)

The demo models a single pre-departure trip per bus, with every rider headed to Campus. Bookings and incidents are in memory and start from the selected sample network each run. The website runs the C routing and booking engine through WebAssembly, and the HTML, CSS, and JavaScript display the simulation and its results.

The C tests exercise consolidation and cascading cuts, compare routing with a scan-based Dijkstra reference over 40 deterministic generated graphs, and verify the incident workflow, eligibility, priority and FIFO ordering, capacity, lookup, invalid input, and undo.
