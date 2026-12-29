#ifndef BMTC_ENGINE_H
#define BMTC_ENGINE_H

#include <stdint.h>

enum { BMTC_WALK = 1, BMTC_BUS = 2, BMTC_MAX_OPTIONS = 3 };
enum {
    BMTC_FIELD_KIND, BMTC_FIELD_ARRIVAL, BMTC_FIELD_WALK_METERS,
    BMTC_FIELD_WALK_SECONDS, BMTC_FIELD_LEG_COUNT, BMTC_FIELD_TRIP,
    BMTC_FIELD_ROUTE, BMTC_FIELD_BOARD_STOP, BMTC_FIELD_ALIGHT_STOP,
    BMTC_FIELD_DEPARTURE, BMTC_FIELD_LEG_ARRIVAL
};

/* Each connection is one scheduled hop between consecutive stops on one trip. */
typedef struct {
    int32_t from_stop, to_stop;
    int32_t departure, arrival; /* Unix seconds; GTFS/GTFS-RT normalized by the caller. */
    int32_t trip_run, trip_index, route_index;
    int32_t sequence;
} BmtcConnection;

typedef struct {
    int32_t kind; /* 0 walk-only, 1 direct bus, 2 one transfer */
    int32_t arrival;
    int32_t walk_meters, walk_seconds;
    int32_t leg_count;
    int32_t trip[2], route[2];
    int32_t board_stop[2], alight_stop[2];
    int32_t departure[2], leg_arrival[2];
} BmtcOption;

int bmtc_load_roads(int node_count, const int32_t *node_lat_lon_e6,
                    int edge_count, const int32_t *edge_rows);
int bmtc_load_stops(int stop_count, const int32_t *stop_lat_lon_e6);
int bmtc_query(double origin_lat, double origin_lon, int destination_stop,
               int32_t now, const BmtcConnection *connections,
               int connection_count, int trip_run_count);
int bmtc_option_count(void);
int bmtc_option_field(int option, int field, int leg);
int bmtc_walk_path_count(void);
int bmtc_walk_path_node(int index);
int bmtc_walk_route_to_stop(int stop);
int bmtc_walk_path_meters(void);
int bmtc_walk_path_seconds(void);
int bmtc_road_node_lat_e6(int node);
int bmtc_road_node_lon_e6(int node);
int bmtc_stop_count(void);
int bmtc_stop_road_node(int stop);
int bmtc_close_road(int edge, int closed);
int bmtc_block_road_between(double lat1, double lon1, double lat2, double lon2);
void bmtc_clear_road_closures(void);
int bmtc_closure_path_count(void);
int bmtc_closure_path_node(int index);
int bmtc_bus_route_between(double lat1, double lon1, double lat2, double lon2);
int bmtc_bus_route(int from_stop, int to_stop);
int bmtc_bus_route_minutes(void);
int bmtc_bus_route_path_count(void);
int bmtc_bus_route_path_node(int index);

#endif
