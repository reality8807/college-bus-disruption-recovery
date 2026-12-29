#include "routing.h"
#include "fib_heap.h"

#include <limits.h>
#include <stddef.h>

static bool valid_stop(const Graph *graph, int stop)
{
    return stop >= 0 && stop < graph->stop_count;
}

int graph_add_stop(Graph *graph, const char *name)
{
    if (graph->stop_count == MAX_STOPS || !name || !*name)
        return -1;
    int stop = graph->stop_count++;
    graph->stops[stop] = name;
    graph->first_road[stop] = -1;
    return stop;
}

int graph_add_road(Graph *graph, int from, int to, int minutes)
{
    if (graph->road_count == MAX_ROADS || !valid_stop(graph, from) ||
        !valid_stop(graph, to) || minutes < 0 || minutes > MAX_ROAD_MINUTES)
        return -1;
    int id = graph->road_count++;
    graph->roads[id] = (Road){from, to, minutes, graph->first_road[from]};
    graph->first_road[from] = id;
    return id;
}

static void record_decrease(RoutingStats *stats, int stop, int before, int after)
{
    ++stats->decreases;
    if (stats->event_count < TRACE_LIMIT)
        stats->events[stats->event_count++] = (DecreaseEvent){stop, before, after};
}

static void record_heap_nodes(HeapTraceStep *step, const FibNode *first)
{
    if (!first)
        return;
    const FibNode *node = first;
    do {
        step->nodes[step->count++] = (HeapTraceNode){
            node->id, node->key, node->parent ? node->parent->id : -1, node->marked
        };
        record_heap_nodes(step, node->child);
        node = node->right;
    } while (node != first);
}

static void record_heap_step(HeapTrace *trace, const FibHeap *heap, HeapOperation operation,
                             int stop, int minutes, int previous_minutes, int via)
{
    if (!trace)
        return;
    HeapTraceStep *step = &trace->steps[trace->count++];
    step->operation = operation;
    step->stop = stop;
    step->minutes = minutes;
    step->previous_minutes = previous_minutes;
    step->via = via;
    step->minimum = heap->min ? heap->min->id : -1;
    step->count = 0;
    record_heap_nodes(step, heap->min);
}

RouteResult graph_route_traced(const Graph *graph, const bool closed[MAX_ROADS],
                               int from, int to, RoutingStats *stats, HeapTrace *trace)
{
    RouteResult result = {0};
    if (trace)
        trace->count = 0;
    if (!valid_stop(graph, from) || !valid_stop(graph, to))
        return result;

    FibHeap heap = {0};
    FibNode nodes[MAX_STOPS];
    int distances[MAX_STOPS], previous[MAX_STOPS];
    bool settled[MAX_STOPS] = {0};
    for (int i = 0; i < graph->stop_count; ++i) {
        distances[i] = INT_MAX;
        previous[i] = -1;
    }
    distances[from] = 0;
    fib_insert(&heap, &nodes[from], from, 0);
    record_heap_step(trace, &heap, HEAP_INSERT, from, 0, -1, -1);
    if (stats)
        ++stats->inserts;

    FibNode *min;
    while ((min = fib_extract_min(&heap))) {
        int stop = min->id;
        record_heap_step(trace, &heap, HEAP_EXTRACT_MIN, stop, min->key, -1, -1);
        if (stats)
            ++stats->extracts;
        if (stop == to)
            break;
        settled[stop] = true;
        for (int id = graph->first_road[stop]; id >= 0; id = graph->roads[id].next) {
            const Road *road = &graph->roads[id];
            int next = road->to;
            if (settled[next] || (closed && closed[id]))
                continue;
            int candidate = distances[stop] + road->minutes;
            if (candidate >= distances[next])
                continue;
            if (distances[next] == INT_MAX) {
                fib_insert(&heap, &nodes[next], next, candidate);
                record_heap_step(trace, &heap, HEAP_INSERT, next, candidate, -1, stop);
                if (stats)
                    ++stats->inserts;
            } else {
                fib_decrease_key(&heap, &nodes[next], candidate);
                record_heap_step(trace, &heap, HEAP_DECREASE_KEY, next, candidate,
                                 distances[next], stop);
                if (stats)
                    record_decrease(stats, next, distances[next], candidate);
            }
            distances[next] = candidate;
            previous[next] = stop;
        }
    }
    if (!min)
        return result;

    int reverse[MAX_STOPS], count = 0;
    for (int stop = to; stop >= 0; stop = previous[stop])
        reverse[count++] = stop;
    result.reachable = true;
    result.minutes = distances[to];
    result.count = count;
    for (int i = 0; i < count; ++i)
        result.stops[i] = reverse[count - i - 1];
    return result;
}

RouteResult graph_route(const Graph *graph, const bool closed[MAX_ROADS],
                        int from, int to, RoutingStats *stats)
{
    return graph_route_traced(graph, closed, from, to, stats, NULL);
}
