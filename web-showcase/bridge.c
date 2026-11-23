#include "campus.h"

#define EXPORT(name) __attribute__((export_name(#name)))

static Campus campus;
static IncidentResult incident;
static RoutingStats stats;
static RouteResult query;
static char name[NAME_SIZE];

EXPORT(web_reset) void web_reset(int extended)
{
    if (extended)
        campus_reset_extended(&campus);
    else
        campus_reset(&campus);
}
EXPORT(web_destination) int web_destination(void) { return campus.destination; }
EXPORT(web_undo) int web_undo(void) { return campus_undo(&campus); }
EXPORT(web_history) int web_history(void) { return campus.history_count; }
EXPORT(web_close) int web_close(int road) { return campus_close_road(&campus, road, &incident); }
EXPORT(web_cancel) int web_cancel(int bus) { return campus_cancel_bus(&campus, bus, &incident); }
EXPORT(web_name) char *web_name(void) { return name; }
EXPORT(web_book) int web_book(int id, int pickup, int priority)
{
    return campus_request(&campus, id, name, pickup, priority ? PRIORITY : STANDARD);
}

EXPORT(web_stop_count) int web_stop_count(void) { return campus.graph.stop_count; }
EXPORT(web_stop) const char *web_stop(int index) { return campus.graph.stops[index]; }
EXPORT(web_road_count) int web_road_count(void) { return campus.graph.road_count; }
EXPORT(web_road_from) int web_road_from(int index) { return campus.graph.roads[index].from; }
EXPORT(web_road_to) int web_road_to(int index) { return campus.graph.roads[index].to; }
EXPORT(web_road_minutes) int web_road_minutes(int index) { return campus.graph.roads[index].minutes; }
EXPORT(web_road_closed) int web_road_closed(int index) { return campus.state.closed[index]; }

EXPORT(web_bus_count) int web_bus_count(void) { return campus.state.bus_count; }
EXPORT(web_bus_id) int web_bus_id(int index) { return campus.state.buses[index].id; }
EXPORT(web_bus_status) int web_bus_status(int index) { return campus_bus_status(&campus.state.buses[index]); }
EXPORT(web_bus_capacity) int web_bus_capacity(int index) { return campus.state.buses[index].capacity; }
EXPORT(web_bus_load) int web_bus_load(int index) { return campus_bus_load(&campus, web_bus_id(index)); }
EXPORT(web_bus_minutes) int web_bus_minutes(int index) { return campus.state.buses[index].route.minutes; }
EXPORT(web_bus_route_count) int web_bus_route_count(int index) { return campus.state.buses[index].route.count; }
EXPORT(web_bus_route_stop) int web_bus_route_stop(int index, int stop) { return campus.state.buses[index].route.stops[stop]; }
EXPORT(web_bus_pickup_count) int web_bus_pickup_count(int index) { return campus.state.buses[index].pickup_count; }
EXPORT(web_bus_pickup) int web_bus_pickup(int index, int stop) { return campus.state.buses[index].pickups[stop]; }

EXPORT(web_student_count) int web_student_count(void) { return campus.state.student_count; }
EXPORT(web_student_id) int web_student_id(int index) { return campus.state.students[index].id; }
EXPORT(web_student_name) const char *web_student_name(int index) { return campus.state.students[index].name; }
EXPORT(web_student_pickup) int web_student_pickup(int index) { return campus.state.students[index].pickup; }
EXPORT(web_student_bus) int web_student_bus(int index) { return campus.state.students[index].bus_id; }
EXPORT(web_student_priority) int web_student_priority(int index) { return campus.state.students[index].priority == PRIORITY; }
EXPORT(web_student_wait) int web_student_wait(int index) { return campus_wait_reason(&campus, &campus.state.students[index]); }
EXPORT(web_find) int web_find(int id)
{
    const Student *student = campus_find_student(&campus, id);
    return student ? (int)(student - campus.state.students) : -1;
}

EXPORT(web_route) int web_route(int from, int to)
{
    stats = (RoutingStats){0};
    query = graph_route(&campus.graph, campus.state.closed, from, to, &stats);
    return query.reachable;
}
EXPORT(web_route_minutes) int web_route_minutes(void) { return query.minutes; }
EXPORT(web_route_count) int web_route_count(void) { return query.count; }
EXPORT(web_route_stop) int web_route_stop(int index) { return query.stops[index]; }

static const RoutingStats *trace(int from_incident)
{
    return from_incident ? &incident.routing : &stats;
}
EXPORT(web_inserts) int web_inserts(int source) { return (int)trace(source)->inserts; }
EXPORT(web_extracts) int web_extracts(int source) { return (int)trace(source)->extracts; }
EXPORT(web_decreases) int web_decreases(int source) { return (int)trace(source)->decreases; }
EXPORT(web_trace_count) int web_trace_count(int source) { return trace(source)->event_count; }
EXPORT(web_trace_stop) int web_trace_stop(int source, int i) { return trace(source)->events[i].stop; }
EXPORT(web_trace_before) int web_trace_before(int source, int i) { return trace(source)->events[i].old_minutes; }
EXPORT(web_trace_after) int web_trace_after(int source, int i) { return trace(source)->events[i].new_minutes; }
