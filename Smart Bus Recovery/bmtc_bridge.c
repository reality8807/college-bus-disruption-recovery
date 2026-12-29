#include "bmtc_engine.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define EXPORT(name) __attribute__((export_name(#name)))

EXPORT(bmtc_alloc) uint32_t bmtc_alloc(uint32_t bytes)
{
    return (uint32_t)(uintptr_t)malloc(bytes ? bytes : 1);
}

EXPORT(bmtc_free) void bmtc_free(uint32_t pointer)
{
    free((void *)(uintptr_t)pointer);
}

EXPORT(bmtc_web_load_roads) int bmtc_web_load_roads(int nodes, uint32_t node_data,
                                                    int edges, uint32_t edge_data)
{
    return bmtc_load_roads(nodes, (const int32_t *)(uintptr_t)node_data,
                           edges, (const int32_t *)(uintptr_t)edge_data);
}

EXPORT(bmtc_web_load_stops) int bmtc_web_load_stops(int stops, uint32_t stop_data)
{
    return bmtc_load_stops(stops, (const int32_t *)(uintptr_t)stop_data);
}

EXPORT(bmtc_web_query) int bmtc_web_query(double latitude, double longitude,
                                          int destination_stop, int32_t now,
                                          uint32_t connections, int connection_count,
                                          int trip_run_count)
{
    return bmtc_query(latitude, longitude, destination_stop, now,
                      (const BmtcConnection *)(uintptr_t)connections,
                      connection_count, trip_run_count);
}

EXPORT(bmtc_web_option_count) int bmtc_web_option_count(void) { return bmtc_option_count(); }
EXPORT(bmtc_web_option_field) int bmtc_web_option_field(int option, int field, int leg)
{
    return bmtc_option_field(option, field, leg);
}
EXPORT(bmtc_web_walk_path_count) int bmtc_web_walk_path_count(void) { return bmtc_walk_path_count(); }
EXPORT(bmtc_web_walk_path_node) int bmtc_web_walk_path_node(int index) { return bmtc_walk_path_node(index); }
EXPORT(bmtc_web_walk_route_to_stop) int bmtc_web_walk_route_to_stop(int stop) { return bmtc_walk_route_to_stop(stop); }
EXPORT(bmtc_web_walk_path_meters) int bmtc_web_walk_path_meters(void) { return bmtc_walk_path_meters(); }
EXPORT(bmtc_web_walk_path_seconds) int bmtc_web_walk_path_seconds(void) { return bmtc_walk_path_seconds(); }
EXPORT(bmtc_web_road_lat) int bmtc_web_road_lat(int node) { return bmtc_road_node_lat_e6(node); }
EXPORT(bmtc_web_road_lon) int bmtc_web_road_lon(int node) { return bmtc_road_node_lon_e6(node); }
EXPORT(bmtc_web_close_road) int bmtc_web_close_road(int edge, int closed) { return bmtc_close_road(edge, closed); }
EXPORT(bmtc_web_block_road_between) int bmtc_web_block_road_between(double a, double b, double c, double d) { return bmtc_block_road_between(a,b,c,d); }
EXPORT(bmtc_web_clear_road_closures) void bmtc_web_clear_road_closures(void) { bmtc_clear_road_closures(); }
EXPORT(bmtc_web_closure_path_count) int bmtc_web_closure_path_count(void) { return bmtc_closure_path_count(); }
EXPORT(bmtc_web_closure_path_node) int bmtc_web_closure_path_node(int i) { return bmtc_closure_path_node(i); }
EXPORT(bmtc_web_bus_route_between) int bmtc_web_bus_route_between(double a,double b,double c,double d) { return bmtc_bus_route_between(a,b,c,d); }
EXPORT(bmtc_web_bus_route) int bmtc_web_bus_route(int from, int to) { return bmtc_bus_route(from, to); }
EXPORT(bmtc_web_bus_route_minutes) int bmtc_web_bus_route_minutes(void) { return bmtc_bus_route_minutes(); }
EXPORT(bmtc_web_bus_path_count) int bmtc_web_bus_path_count(void) { return bmtc_bus_route_path_count(); }
EXPORT(bmtc_web_bus_path_node) int bmtc_web_bus_path_node(int index) { return bmtc_bus_route_path_node(index); }
