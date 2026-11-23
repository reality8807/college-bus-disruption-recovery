# College Bus Disruption Recovery

The project simulates how a college transport coordinator handles a road closure or bus cancellation. Its main feature is the connection between **route recovery and seat recovery**. When a bus can still reach its scheduled pickups, it takes a detour and its riders keep their seats. When it can no longer serve the trip, the system looks for backup seats and explains who is still waiting.

## Features you can use

Run `.\campus-bus-live.exe` in PowerShell for the numbered menu, or `.\campus-bus-live.exe --live` for the live Windows dashboard. Both use the same C routing and booking logic.

| Menu | Live dashboard | What it does |
|---|---|---|
| **1. View buses and routes** | Always visible | Shows each bus’s path, estimated trip time, and booked seats versus capacity. The numbered menu also lists the scheduled pickups. |
| **2. View waiting lists** | `waiting` | Shows priority and standard queues separately. Each rider’s entry explains whether eligible buses are full or no usable bus serves their pickup. |
| **3. Register seat request** | `book 104 3 S Alex` | Takes a student ID, pickup stop, priority, and name. `P` means priority and `S` means standard. The system assigns a seat if possible or queues the request. Duplicate student IDs are rejected. |
| **4. Find student** | `find 103` | Looks up a student by ID and shows their pickup and whether they have a seat or are waiting. |
| **5. Close a road** | `close 1` | Closes a directed road and recalculates bus routes through their scheduled pickups in order. If any required leg becomes unreachable, the bus is marked **blocked** and its riders enter seat recovery. The incident output shows the impact on buses and students. |
| **6. Cancel a bus** | `cancel 1` | Takes a bus out of service and tries to rebook its riders. Students already booked on usable buses keep their seats. |
| **7. Undo last change** | `undo` | Reverses the most recent successful booking, closure, or cancellation. It restores routes, assignments, and waiting lists together. The program keeps up to **16** changes. |
| **8. Reset demo** | `reset` | Restores the original map, buses, and sample bookings, and clears undo history. |
| **9. Find shortest path** | `route 3 6` | Finds the fastest open path between two stops and displays its travel time and heap operation counts. This is a route query, independent of whether a bus has a spare seat. |
| **0. Exit** | `quit` or **Ctrl+C** | Returns to the shell. |

[Numbered menu source](main.c) · [Live dashboard source](live.c)

## How the system makes decisions

- **Routing.** The map is a directed graph with travel times in minutes. Dijkstra finds the fastest open path for each leg of a bus’s trip, from its depot through its scheduled pickups to Campus. A **Fibonacci min-heap** holds the best time found so far for each discovered stop. When a faster path is found, `decrease_key` updates that stop’s existing heap entry. The program shows counts for inserts, extractions, and decreases. [Routing code](routing.c) · [Fibonacci heap code](fib_heap.c)
- **Seat recovery.** The program processes **priority riders first**, then standard riders. Each queue follows original request order. A replacement bus must serve the student’s scheduled pickup and have a free seat. If several buses qualify, the program picks the shortest ride from the pickup to Campus, breaking ties by lower bus ID. This greedy policy assigns one rider at a time, so a different assignment could sometimes seat more riders across the fleet. [Booking and recovery code](campus.c)
- **Lookup and undo.** A hash table maps student IDs to their records. A stack stores snapshots before changes so undo can restore all related data in one step. [State and data structures](campus.h)

## What the live demo shows

Type `demo` from the initial dashboard. After **5 seconds**, Library → Campus closes. Both buses keep their Library pickup and take the five-minute detour through Market and Junction. After **12 seconds** from the start, Bus 1 is cancelled. **Priya** gets Bus 2’s last seat because she has priority, **Sam** waits, and **Mira** keeps her existing seat.

You can start typing `find 103` before the countdown ends and submit it afterward. The dashboard refreshes above the command line while preserving what you typed. Use `roads` and `stops` to look up IDs, `help` to list commands, and `stop` to cancel pending demo events. [Demo walkthrough and build instructions](README.md)

The demo starts with two buses, six stops, and three student bookings. It models one trip per bus before departure, with all riders headed to Campus. Changes are kept in memory for the current run.
