#ifndef ROUTING_H
#define ROUTING_H

#include <stdbool.h>

enum { MAX_STOPS = 32, MAX_ROADS = 96, MAX_ROAD_MINUTES = 10000, TRACE_LIMIT = 24 };

typedef struct {
    int from, to, minutes, next;
} Road;

typedef struct {
    const char *stops[MAX_STOPS];
    int first_road[MAX_STOPS];
    Road roads[MAX_ROADS];
    int stop_count, road_count;
} Graph;

typedef struct {
    bool reachable;
    int minutes, count;
    int stops[MAX_STOPS];
} RouteResult;

typedef struct {
    int stop, old_minutes, new_minutes;
} DecreaseEvent;

typedef struct {
    unsigned inserts, extracts, decreases;
    int event_count;
    DecreaseEvent events[TRACE_LIMIT];
} RoutingStats;

/* A zero-initialized graph is empty. Stop names are borrowed from the caller. */
int graph_add_stop(Graph *graph, const char *name);
int graph_add_road(Graph *graph, int from, int to, int minutes);
/* Optional stats accumulate across calls. A NULL closure array means all roads are open. */
RouteResult graph_route(const Graph *graph, const bool closed[MAX_ROADS],
                        int from, int to, RoutingStats *stats);

#endif
