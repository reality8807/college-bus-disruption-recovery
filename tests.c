#include "campus.h"
#include "fib_heap.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do {                                          \
    if (!(condition)) {                                                \
        fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE);                                            \
    }                                                                  \
} while (0)

static Campus campus;

static void test_cascading_cut(void)
{
    enum { NODES = 65 };
    FibHeap heap = {0};
    FibNode nodes[NODES];
    for (int i = 0; i < NODES; ++i)
        fib_insert(&heap, &nodes[i], i, i);
    CHECK(fib_extract_min(&heap) == &nodes[0]);
    CHECK(heap.min->degree == 6);

    FibNode *parent = NULL;
    for (int i = 1; i < NODES; ++i) {
        if (nodes[i].parent && nodes[i].degree >= 2) {
            parent = &nodes[i];
            break;
        }
    }
    CHECK(parent != NULL);
    FibNode *first = parent->child;
    FibNode *second = first->right;
    FibNode *grandparent = parent->parent;
    unsigned grandparent_degree = grandparent->degree;
    fib_decrease_key(&heap, first, -1);
    CHECK(!first->parent && parent->marked && parent->parent == grandparent);
    fib_decrease_key(&heap, second, -2);
    CHECK(!second->parent && !parent->parent && !parent->marked);
    CHECK(grandparent->degree == grandparent_degree - 1);
    CHECK(fib_extract_min(&heap) == second);
    CHECK(fib_extract_min(&heap) == first);

    int previous = -1;
    for (int i = 3; i < NODES; ++i) {
        FibNode *node = fib_extract_min(&heap);
        CHECK(node && node->key > previous);
        previous = node->key;
    }
    CHECK(fib_extract_min(&heap) == NULL);
}

static void scan_distances(const Graph *graph, const bool closed[MAX_ROADS],
                           int start, int distances[MAX_STOPS])
{
    bool settled[MAX_STOPS] = {0};
    for (int i = 0; i < graph->stop_count; ++i)
        distances[i] = INT_MAX;
    distances[start] = 0;
    for (;;) {
        int next = -1;
        for (int i = 0; i < graph->stop_count; ++i)
            if (!settled[i] && distances[i] != INT_MAX &&
                (next < 0 || distances[i] < distances[next]))
                next = i;
        if (next < 0)
            return;
        settled[next] = true;
        for (int i = 0; i < graph->road_count; ++i) {
            const Road *road = &graph->roads[i];
            if (closed[i] || road->from != next)
                continue;
            int candidate = distances[next] + road->minutes;
            if (candidate < distances[road->to])
                distances[road->to] = candidate;
        }
    }
}

static unsigned random_below(unsigned limit)
{
    static uint32_t seed = 0x47a6c9e3u;
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) % limit;
}

static void test_route_against_reference(void)
{
    enum { TRIALS = 40 };
    for (int trial = 0; trial < TRIALS; ++trial) {
        Graph graph = {0};
        bool closed[MAX_ROADS] = {0};
        int count = 2 + (int)random_below(MAX_STOPS - 1);
        for (int i = 0; i < count; ++i)
            CHECK(graph_add_stop(&graph, "Stop") == i);
        CHECK(graph_add_road(&graph, 0, 1, -1) < 0);
        for (int i = 0; i < MAX_ROADS; ++i) {
            int from = (int)random_below((unsigned)count);
            int to = (int)random_below((unsigned)count);
            int minutes = (int)random_below(41);
            CHECK(graph_add_road(&graph, from, to, minutes) == i);
            closed[i] = random_below(3) == 0;
        }
        for (int from = 0; from < count; ++from) {
            int expected[MAX_STOPS];
            scan_distances(&graph, closed, from, expected);
            for (int to = 0; to < count; ++to) {
                RouteResult result = graph_route(&graph, closed, from, to, NULL);
                CHECK(result.reachable == (expected[to] != INT_MAX));
                if (!result.reachable)
                    continue;
                CHECK(result.minutes == expected[to]);
                CHECK(result.count > 0 && result.count <= count);
                CHECK(result.stops[0] == from && result.stops[result.count - 1] == to);
                int sum = 0;
                for (int leg = 1; leg < result.count; ++leg) {
                    int weight = INT_MAX;
                    for (int i = 0; i < graph.road_count; ++i) {
                        const Road *road = &graph.roads[i];
                        if (!closed[i] && road->from == result.stops[leg - 1] &&
                            road->to == result.stops[leg] && road->minutes < weight)
                            weight = road->minutes;
                    }
                    CHECK(weight != INT_MAX);
                    sum += weight;
                }
                CHECK(sum == result.minutes);
            }
        }
    }
}

static int booked_on(int id)
{
    const Student *student = campus_find_student(&campus, id);
    CHECK(student != NULL);
    return student->bus_id;
}

static void test_incident_demo(void)
{
    IncidentResult result;
    campus_reset(&campus);
    CHECK(campus.state.buses[0].route.minutes == 6);
    CHECK(campus.state.buses[1].route.minutes == 7);
    CHECK(booked_on(101) == 1 && booked_on(102) == 1 && booked_on(103) == 2);
    CHECK(campus_close_road(&campus, 0, &result) == CAMPUS_OK);
    CHECK(result.bus_count == 2 && result.student_count == 3);
    int junction = campus.graph.roads[6].to;
    bool traced = false;
    for (int i = 0; i < result.routing.event_count; ++i) {
        DecreaseEvent event = result.routing.events[i];
        if (event.stop == junction && event.old_minutes == 6 && event.new_minutes == 3)
            traced = true;
    }
    CHECK(traced);
    CHECK(result.buses[0].before_route.minutes == 6 && result.buses[0].after_route.minutes == 7);
    const BusRoute *detour = &result.buses[0].after_route;
    CHECK(detour->count == 5 && detour->remaining[0] == 5);
    CHECK(detour->stops[1] == campus.state.buses[0].pickups[0]);
    CHECK(detour->stops[2] == campus.graph.roads[3].to);
    CHECK(detour->stops[3] == junction);
    CHECK(campus.state.buses[1].route.minutes == 8);
    CHECK(campus_close_road(&campus, 0, NULL) == CAMPUS_ALREADY_APPLIED);
    CHECK(campus_cancel_bus(&campus, 1, &result) == CAMPUS_OK);
    CHECK(result.bus_count == 1 && result.student_count == 2);
    CHECK(result.buses[0].after_status == BUS_CANCELLED);
    CHECK(booked_on(101) == 0 && booked_on(102) == 2 && booked_on(103) == 2);
    CHECK(result.students[0].student_id == 101 &&
          result.students[0].wait_reason == ALL_ELIGIBLE_FULL);
    CHECK(result.students[1].student_id == 102 && result.students[1].after_bus == 2);
    CHECK(campus_bus_load(&campus, 2) == 2);
    CHECK(campus_cancel_bus(&campus, 1, NULL) == CAMPUS_ALREADY_APPLIED);
    CHECK(campus_undo(&campus));
    CHECK(campus.state.closed[0] && !campus.state.buses[0].cancelled);
    CHECK(booked_on(101) == 1 && booked_on(102) == 1);
    CHECK(campus.state.buses[0].route.minutes == 7);
    CHECK(campus_undo(&campus));
    CHECK(!campus.state.closed[0] && campus.state.buses[0].route.minutes == 6);
    CHECK(!campus_undo(&campus));
}

static void test_unreachable(void)
{
    IncidentResult result;
    campus_reset(&campus);
    CHECK(campus_close_road(&campus, 1, &result) == CAMPUS_OK);
    CHECK(result.bus_count == 1 && result.buses[0].after_status == BUS_BLOCKED);
    CHECK(booked_on(101) == 0 && booked_on(102) == 2 && booked_on(103) == 2);
    CHECK(campus_close_road(&campus, 2, &result) == CAMPUS_OK);
    CHECK(result.buses[0].after_status == BUS_BLOCKED);
    CHECK(booked_on(101) == 0 && booked_on(102) == 0 && booked_on(103) == 0);
    CHECK(campus_wait_reason(&campus, campus_find_student(&campus, 101)) == NO_USABLE_PICKUP);
    CHECK(!graph_route(&campus.graph, campus.state.closed, 0, campus.destination, NULL).reachable);
}

static void test_waiting_and_lookup(void)
{
    campus_reset(&campus);
    int library = campus.state.buses[0].pickups[0];
    int market = campus.graph.roads[3].to;
    CHECK(campus_request(&campus, 101, "Duplicate", library, STANDARD) == CAMPUS_DUPLICATE);
    CHECK(campus_request(&campus, 104, "", library, STANDARD) == CAMPUS_INVALID);
    CHECK(campus_request(&campus, 104, "Campus", campus.destination, STANDARD) == CAMPUS_INVALID);
    CHECK(campus_cancel_bus(&campus, 88, NULL) == CAMPUS_INVALID);
    CHECK(campus_close_road(&campus, MAX_ROADS, NULL) == CAMPUS_INVALID);
    CHECK(!campus_undo(&campus));

    CHECK(campus_close_road(&campus, 0, NULL) == CAMPUS_OK);
    CHECK(campus_request(&campus, 104, "Market rider", market, PRIORITY) == CAMPUS_OK);
    CHECK(booked_on(104) == 0 && campus_bus_load(&campus, 2) == 1);
    CHECK(campus_wait_reason(&campus, campus_find_student(&campus, 104)) == NO_USABLE_PICKUP);
    CHECK(campus_request(&campus, 358, "ID hash collision", library, STANDARD) == CAMPUS_OK);
    CHECK(booked_on(358) == 2 && booked_on(101) == 1);
    CHECK(campus_request(&campus, 105, "First waiting", library, STANDARD) == CAMPUS_OK);
    CHECK(campus_request(&campus, 106, "Second waiting", library, STANDARD) == CAMPUS_OK);
    const WaitQueue *queue = &campus.state.waiting[STANDARD];
    const Student *head = &campus.state.students[queue->head - 1];
    const Student *tail = &campus.state.students[queue->tail - 1];
    CHECK(head->id == 105 && tail->id == 106);
    CHECK(head->next_waiting == queue->tail && !tail->next_waiting);
    CHECK(campus_undo(&campus) && !campus_find_student(&campus, 106));
    CHECK(campus.state.waiting[STANDARD].head == campus.state.waiting[STANDARD].tail);

    campus_reset(&campus);
    campus.state.students[1].priority = STANDARD;
    CHECK(campus_cancel_bus(&campus, 1, NULL) == CAMPUS_OK);
    CHECK(booked_on(101) == 2 && booked_on(102) == 0);
}

static void test_bus_preference(void)
{
    campus_reset(&campus);
    Bus *buses = campus.state.buses;
    int library = buses[0].pickups[0];
    buses[2] = buses[0];
    buses[0] = buses[1];
    buses[0].id = 9;
    campus.state.bus_count = 3;
    CHECK(campus_request(&campus, 104, "Tie", library, STANDARD) == CAMPUS_OK);
    CHECK(booked_on(104) == 2);
    CHECK(campus_undo(&campus));
    buses[1].pickups[1] = campus.graph.roads[3].to;
    buses[1].pickup_count = 2;
    CHECK(campus_close_road(&campus, 4, NULL) == CAMPUS_OK);
    CHECK(buses[1].route.remaining[0] == 5 && buses[0].route.remaining[0] == 4);
    CHECK(campus_request(&campus, 104, "Faster ride", library, STANDARD) == CAMPUS_OK);
    CHECK(booked_on(104) == 9);
}

static void test_capacity_and_history_limits(void)
{
    campus_reset(&campus);
    int library = campus.state.buses[0].pickups[0];
    for (int i = 3; i < MAX_STUDENTS; ++i)
        CHECK(campus_request(&campus, 1000 + i, "Additional rider", library, STANDARD) == CAMPUS_OK);
    CHECK(campus_request(&campus, 2000, "Over limit", library, STANDARD) == CAMPUS_LIMIT);
    CHECK(campus_bus_load(&campus, 1) == 2 && campus_bus_load(&campus, 2) == 2);
    for (int i = 0; i < HISTORY_LIMIT; ++i)
        CHECK(campus_undo(&campus));
    CHECK(!campus_undo(&campus) && campus.state.student_count == MAX_STUDENTS - HISTORY_LIMIT);
    CHECK(!campus_find_student(&campus, 1000 + MAX_STUDENTS - 1));
    campus_reset(&campus);
    CHECK(campus.state.student_count == 3 && !campus_undo(&campus));
}

int main(void)
{
    test_cascading_cut();
    test_route_against_reference();
    test_incident_demo();
    test_unreachable();
    test_waiting_and_lookup();
    test_bus_preference();
    test_capacity_and_history_limits();
    puts("All campus bus tests passed.");
    return 0;
}
