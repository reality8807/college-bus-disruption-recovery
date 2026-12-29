#include "bmtc_engine.h"
#include "fib_heap.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define WALK_CELL_METERS 250.0
#define WALK_SPEED_MPS 1.2
#define MAX_INITIAL_WALK_METERS 1800
#define MAX_INITIAL_WALK_SECONDS 1500
#define MAX_BUS_JOURNEY_SECONDS (4 * 60 * 60)
#define BUS_WALK_TIME_MARGIN_SECONDS (15 * 60)
#define MAX_CONNECTIONS 3000000
#define MAX_PATH_LABELS 1000000

typedef struct {
    int32_t lat, lon;
    int32_t first_edge;
    int32_t cell_next;
    int32_t x_cell, y_cell;
} StreetNode;

typedef struct {
    int32_t from, to, length_m, bus_speed_kmh, flags, next;
    unsigned char closed;
} StreetEdge;

typedef struct {
    int32_t stop_node;
    int32_t lat, lon;
    int32_t snap_meters;
} TransitStop;

typedef struct {
    int32_t kind, previous;
    int32_t trip, trip_run, route, board, alight, departure, arrival;
} PathLabel;

typedef struct {
    int reachable;
    int32_t path, board, departure;
    int32_t walk_meters, walk_seconds;
} OnTrip;

static StreetNode *street_nodes;
static StreetEdge *street_edges;
static TransitStop *transit_stops;
static int32_t *cell_heads;
static int street_node_count, street_edge_count, transit_stop_count;
static int grid_width, grid_height;
static double street_min_x, street_min_y;
static int32_t *distance_seconds, *distance_meters, *previous_node, *previous_edge;
static FibNode *heap_nodes;
static unsigned char *settled;
static int32_t *reverse_path;
static int origin_node, destination_node, snapped_origin_walk_meters;
static int32_t origin_lat_e6, origin_lon_e6, walk_path_meters, walk_path_seconds;
static int32_t origin_walk_path[200000];
static int origin_walk_path_count;
static BmtcOption options[BMTC_MAX_OPTIONS];
static int option_count;
static int bus_route_minutes, bus_route_count;
static int32_t bus_route_path[200000];
static int bus_route_path_count;
static unsigned char *closure_edges;
static int32_t closure_path[200000];
static int closure_path_count;
static PathLabel *labels;
static int label_count, label_capacity;

static double x_meters(int32_t lat, int32_t lon)
{
    return ((double)lon / 1e6 - 77.58) * 108800.0;
}

static double y_meters(int32_t lat, int32_t lon)
{
    return ((double)lat / 1e6 - 12.975) * 111320.0;
}

static int cell_index(double value, double origin, int limit)
{
    int cell = (int)floor((value - origin) / WALK_CELL_METERS);
    if (cell < 0) return 0;
    if (cell >= limit) return limit - 1;
    return cell;
}

static int nearest_street_node(int32_t lat_e6, int32_t lon_e6, int max_distance_m)
{
    if (!street_nodes || !street_node_count || !cell_heads) return -1;
    double x = x_meters(lat_e6, lon_e6), y = y_meters(lat_e6, lon_e6);
    int cx = cell_index(x, street_min_x, grid_width), cy = cell_index(y, street_min_y, grid_height);
    double best_sq = (double)max_distance_m * max_distance_m;
    int best = -1;
    /* Cells farther away cannot contain a node within the snap radius.
       The extra ring accounts for points near a cell boundary. */
    int max_ring = (int)ceil(max_distance_m / WALK_CELL_METERS) + 1;
    for (int ring = 0; ring <= max_ring; ++ring) {
        int x0 = cx - ring, x1 = cx + ring;
        int y0 = cy - ring, y1 = cy + ring;
        for (int yy = y0; yy <= y1; ++yy) {
            if (yy < 0 || yy >= grid_height) continue;
            for (int xx = x0; xx <= x1; ++xx) {
                if (xx < 0 || xx >= grid_width || (ring && xx != x0 && xx != x1 && yy != y0 && yy != y1)) continue;
                for (int node = cell_heads[yy * grid_width + xx]; node >= 0; node = street_nodes[node].cell_next) {
                    double dx = x_meters(street_nodes[node].lat, street_nodes[node].lon) - x;
                    double dy = y_meters(street_nodes[node].lat, street_nodes[node].lon) - y;
                    double sq = dx * dx + dy * dy;
                    if (sq < best_sq) { best_sq = sq; best = node; }
                }
            }
        }
        if (best >= 0 && ring * WALK_CELL_METERS > sqrt(best_sq) + WALK_CELL_METERS) break;
    }
    return best;
}

static int nearest_bus_node(int32_t lat_e6, int32_t lon_e6, int max_distance_m)
{
    double x=x_meters(lat_e6,lon_e6), y=y_meters(lat_e6,lon_e6), limit=(double)max_distance_m*max_distance_m, best_sq=limit;
    int best=-1;
    for(int node=0;node<street_node_count;node++){
        int bus_edge=0;
        for(int e=street_nodes[node].first_edge;e>=0;e=street_edges[e].next) if(street_edges[e].flags&BMTC_BUS){bus_edge=1;break;}
        if(!bus_edge)continue;
        double dx=x_meters(street_nodes[node].lat,street_nodes[node].lon)-x,dy=y_meters(street_nodes[node].lat,street_nodes[node].lon)-y,sq=dx*dx+dy*dy;
        if(sq<best_sq){best_sq=sq;best=node;}
    }
    return best;
}

static void free_street(void)
{
    free(street_nodes); free(street_edges); free(cell_heads);
    free(distance_seconds); free(distance_meters); free(previous_node); free(previous_edge);
    free(heap_nodes); free(settled);
    free(reverse_path);
    free(closure_edges); closure_edges = NULL; closure_path_count = 0;
    street_nodes = NULL; street_edges = NULL; cell_heads = NULL;
    distance_seconds = distance_meters = previous_node = previous_edge = NULL;
    heap_nodes = NULL; settled = NULL;
    reverse_path = NULL;
    street_node_count = street_edge_count = 0;
}

int bmtc_load_roads(int node_count, const int32_t *node_lat_lon_e6,
                    int edge_count, const int32_t *edge_rows)
{
    free_street();
    if (node_count <= 0 || edge_count <= 0 || !node_lat_lon_e6 || !edge_rows) return 0;
    street_nodes = calloc((size_t)node_count, sizeof(*street_nodes));
    street_edges = calloc((size_t)edge_count, sizeof(*street_edges));
    if (!street_nodes || !street_edges) { free_street(); return 0; }
    street_node_count = node_count; street_edge_count = edge_count;
    double min_x = 1e30, max_x = -1e30, min_y = 1e30, max_y = -1e30;
    for (int i = 0; i < node_count; ++i) {
        street_nodes[i] = (StreetNode){.lat = node_lat_lon_e6[2 * i], .lon = node_lat_lon_e6[2 * i + 1], .first_edge = -1, .cell_next = -1};
        double x = x_meters(street_nodes[i].lat, street_nodes[i].lon), y = y_meters(street_nodes[i].lat, street_nodes[i].lon);
        if (x < min_x) min_x = x; if (x > max_x) max_x = x;
        if (y < min_y) min_y = y; if (y > max_y) max_y = y;
    }
    grid_width = (int)ceil((max_x - min_x) / WALK_CELL_METERS) + 1;
    grid_height = (int)ceil((max_y - min_y) / WALK_CELL_METERS) + 1;
    street_min_x = min_x;
    street_min_y = min_y;
    cell_heads = malloc((size_t)grid_width * grid_height * sizeof(*cell_heads));
    distance_seconds = malloc((size_t)node_count * sizeof(*distance_seconds));
    distance_meters = malloc((size_t)node_count * sizeof(*distance_meters));
    previous_node = malloc((size_t)node_count * sizeof(*previous_node));
    previous_edge = malloc((size_t)node_count * sizeof(*previous_edge));
    heap_nodes = malloc((size_t)node_count * sizeof(*heap_nodes));
    settled = calloc((size_t)node_count, sizeof(*settled));
    reverse_path = malloc((size_t)node_count * sizeof(*reverse_path));
    if (!cell_heads || !distance_seconds || !distance_meters || !previous_node || !previous_edge || !heap_nodes || !settled || !reverse_path) { free_street(); return 0; }
    for (int i = 0; i < grid_width * grid_height; ++i) cell_heads[i] = -1;
    for (int i = 0; i < node_count; ++i) {
        int cx = cell_index(x_meters(street_nodes[i].lat, street_nodes[i].lon), street_min_x, grid_width);
        int cy = cell_index(y_meters(street_nodes[i].lat, street_nodes[i].lon), street_min_y, grid_height);
        int bucket = cy * grid_width + cx;
        street_nodes[i].cell_next = cell_heads[bucket]; cell_heads[bucket] = i;
        street_nodes[i].x_cell = cx; street_nodes[i].y_cell = cy;
    }
    for (int i = 0; i < edge_count; ++i) {
        const int32_t *row = edge_rows + i * 5;
        int from = row[0], to = row[1];
        if (from < 0 || from >= node_count || to < 0 || to >= node_count || row[2] <= 0) { free_street(); return 0; }
        street_edges[i] = (StreetEdge){from, to, row[2], row[3], row[4], street_nodes[from].first_edge, 0};
        street_nodes[from].first_edge = i;
    }
    closure_edges = calloc((size_t)edge_count, 1);
    if (!closure_edges) { free_street(); return 0; }
    return 1;
}

int bmtc_load_stops(int stop_count, const int32_t *stop_lat_lon_e6)
{
    free(transit_stops); transit_stops = NULL; transit_stop_count = 0;
    if (stop_count <= 0 || !stop_lat_lon_e6 || !street_nodes) return 0;
    transit_stops = calloc((size_t)stop_count, sizeof(*transit_stops));
    if (!transit_stops) return 0;
    transit_stop_count = stop_count;
    for (int i = 0; i < stop_count; ++i) {
        int32_t lat = stop_lat_lon_e6[2 * i], lon = stop_lat_lon_e6[2 * i + 1];
        int node = nearest_street_node(lat, lon, 600);
        int snap = 0;
        if (node >= 0) {
            double dx = x_meters(lat, lon) - x_meters(street_nodes[node].lat, street_nodes[node].lon);
            double dy = y_meters(lat, lon) - y_meters(street_nodes[node].lat, street_nodes[node].lon);
            snap = (int)ceil(sqrt(dx * dx + dy * dy));
        }
        transit_stops[i] = (TransitStop){node, lat, lon, snap};
    }
    return 1;
}

static int32_t edge_cost(const StreetEdge *edge, int mode)
{
    if (edge->closed || !(edge->flags & mode)) return INT_MAX;
    double speed = mode == BMTC_WALK ? WALK_SPEED_MPS : (edge->bus_speed_kmh > 0 ? edge->bus_speed_kmh / 3.6 : 8.0);
    return (int32_t)ceil(edge->length_m / speed);
}

static int reset_street_search(int start)
{
    if (start < 0 || start >= street_node_count) return 0;
    for (int i = 0; i < street_node_count; ++i) {
        distance_seconds[i] = INT_MAX; distance_meters[i] = INT_MAX;
        previous_node[i] = previous_edge[i] = -1; settled[i] = 0;
        heap_nodes[i] = (FibNode){0};
    }
    distance_seconds[start] = 0; distance_meters[start] = 0;
    return 1;
}

static int run_street_dijkstra_until(int start, int mode, int target, int max_seconds)
{
    if (!reset_street_search(start)) return 0;
    FibHeap heap = {0};
    fib_insert(&heap, &heap_nodes[start], start, 0);
    FibNode *min;
    while ((min = fib_extract_min(&heap))) {
        int node = min->id;
        if (settled[node]) continue;
        if (max_seconds >= 0 && min->key > max_seconds) break;
        settled[node] = 1;
        if (node == target) break;
        for (int edge_id = street_nodes[node].first_edge; edge_id >= 0; edge_id = street_edges[edge_id].next) {
            StreetEdge *edge = &street_edges[edge_id];
            int cost = edge_cost(edge, mode);
            int next = edge->to;
            if (cost == INT_MAX || settled[next] || distance_seconds[node] > INT_MAX - cost) continue;
            int candidate = distance_seconds[node] + cost;
            if (candidate >= distance_seconds[next]) continue;
            int old = distance_seconds[next];
            distance_seconds[next] = candidate;
            distance_meters[next] = distance_meters[node] + edge->length_m;
            previous_node[next] = node; previous_edge[next] = edge_id;
            if (old == INT_MAX) fib_insert(&heap, &heap_nodes[next], next, candidate);
            else fib_decrease_key(&heap, &heap_nodes[next], candidate);
        }
    }
    return 1;
}

static int walk_heuristic_seconds(int node, int target)
{
    /* Slightly underscaled equirectangular distance stays below ground distance
       throughout the Bengaluru extract, giving A* an admissible heuristic. */
    double dx = (street_nodes[target].lon - street_nodes[node].lon) / 1e6 * 108000.0;
    double dy = (street_nodes[target].lat - street_nodes[node].lat) / 1e6 * 111000.0;
    double distance = sqrt(dx * dx + dy * dy);
    return (int)floor(distance / WALK_SPEED_MPS);
}

static int run_street_walk_astar(int start, int target)
{
    if (target < 0 || target >= street_node_count || !reset_street_search(start)) return 0;
    FibHeap heap = {0};
    fib_insert(&heap, &heap_nodes[start], start, walk_heuristic_seconds(start, target));
    FibNode *min;
    while ((min = fib_extract_min(&heap))) {
        int node = min->id;
        if (settled[node]) continue;
        settled[node] = 1;
        if (node == target) break;
        for (int edge_id = street_nodes[node].first_edge; edge_id >= 0; edge_id = street_edges[edge_id].next) {
            StreetEdge *edge = &street_edges[edge_id];
            int cost = edge_cost(edge, BMTC_WALK), next = edge->to;
            if (cost == INT_MAX || settled[next] || distance_seconds[node] > INT_MAX - cost) continue;
            int candidate = distance_seconds[node] + cost;
            if (candidate >= distance_seconds[next]) continue;
            int old = distance_seconds[next];
            distance_seconds[next] = candidate;
            distance_meters[next] = distance_meters[node] + edge->length_m;
            previous_node[next] = node; previous_edge[next] = edge_id;
            int priority = candidate + walk_heuristic_seconds(next, target);
            if (old == INT_MAX) fib_insert(&heap, &heap_nodes[next], next, priority);
            else fib_decrease_key(&heap, &heap_nodes[next], priority);
        }
    }
    return distance_seconds[target] != INT_MAX;
}

static int32_t add_label(PathLabel label)
{
    if (label_count >= MAX_PATH_LABELS) return -1;
    if (label_count == label_capacity) {
        int next = label_capacity ? label_capacity * 2 : 1024;
        if (next > MAX_PATH_LABELS) next = MAX_PATH_LABELS;
        PathLabel *grown = realloc(labels, (size_t)next * sizeof(*labels));
        if (!grown) return -1;
        labels = grown; label_capacity = next;
    }
    labels[label_count] = label;
    return label_count++;
}

static int connection_order(const void *left, const void *right)
{
    const BmtcConnection *a = left, *b = right;
    if (a->departure != b->departure) return a->departure < b->departure ? -1 : 1;
    if (a->trip_run != b->trip_run) return a->trip_run < b->trip_run ? -1 : 1;
    return a->sequence - b->sequence;
}

static void set_bus_option(int option_index, int32_t destination, int rides,
                           const int32_t *best_path, const int32_t *best_arrival,
                           const int32_t *best_walk_meters, const int32_t *best_walk_seconds)
{
    if (option_index >= BMTC_MAX_OPTIONS) return;
    int state = destination * 3 + rides;
    int path_id = best_path[state];
    if (path_id < 0 || best_arrival[state] == INT_MAX) return;
    BmtcOption option = {.kind = rides == 1 ? 1 : 2, .arrival = best_arrival[state],
        .walk_meters = best_walk_meters[state], .walk_seconds = best_walk_seconds[state], .leg_count = 0};
    int32_t legs[2] = {-1, -1}, last_trip_run = -1;
    for (int p = path_id; p >= 0; p = labels[p].previous) {
        if (labels[p].kind != 1 || labels[p].trip_run == last_trip_run) continue;
        if (option.leg_count < 2) legs[option.leg_count++] = p;
        last_trip_run = labels[p].trip_run;
    }
    if (option.leg_count != rides) return;
    for (int i = 0; i < rides; ++i) {
        const PathLabel *leg = &labels[legs[rides - 1 - i]];
        option.trip[i] = leg->trip; option.route[i] = leg->route;
        option.board_stop[i] = leg->board; option.alight_stop[i] = leg->alight;
        option.departure[i] = leg->departure; option.leg_arrival[i] = leg->arrival;
    }
    options[option_index] = option;
    if (option_index >= option_count) option_count = option_index + 1;
}

int bmtc_query(double origin_lat, double origin_lon, int destination_stop,
               int32_t now, const BmtcConnection *input,
               int connection_count, int trip_run_count)
{
    option_count = 0; origin_walk_path_count = 0;
    label_count = 0;
    if (!street_nodes || !transit_stops || destination_stop < 0 || destination_stop >= transit_stop_count ||
        connection_count < 0 || connection_count > MAX_CONNECTIONS || (connection_count && !input) || trip_run_count < 0)
        return 0;
    int32_t lat = (int32_t)llround(origin_lat * 1e6), lon = (int32_t)llround(origin_lon * 1e6);
    origin_node = nearest_street_node(lat, lon, 600);
    origin_lat_e6 = lat; origin_lon_e6 = lon;
    destination_node = transit_stops[destination_stop].stop_node;
    if (origin_node < 0 || destination_node < 0) return 0;

    if (!run_street_dijkstra_until(origin_node, BMTC_WALK, -1, MAX_INITIAL_WALK_SECONDS)) return 0;
    double dx = x_meters(lat, lon) - x_meters(street_nodes[origin_node].lat, street_nodes[origin_node].lon);
    double dy = y_meters(lat, lon) - y_meters(street_nodes[origin_node].lat, street_nodes[origin_node].lon);
    snapped_origin_walk_meters = (int)ceil(sqrt(dx * dx + dy * dy));
    int states = transit_stop_count * 3;
    int32_t *best_arrival = malloc((size_t)states * sizeof(*best_arrival));
    int32_t *best_path = malloc((size_t)states * sizeof(*best_path));
    int32_t *best_walk_meters = malloc((size_t)states * sizeof(*best_walk_meters));
    int32_t *best_walk_seconds = malloc((size_t)states * sizeof(*best_walk_seconds));
    int32_t *best_last_trip = malloc((size_t)states * sizeof(*best_last_trip));
    OnTrip *on_trip = calloc((size_t)trip_run_count * 3, sizeof(*on_trip));
    BmtcConnection *ordered = malloc((size_t)connection_count * sizeof(*ordered));
    if (!best_arrival || !best_path || !best_walk_meters || !best_walk_seconds || !best_last_trip ||
        (trip_run_count && !on_trip) || (connection_count && !ordered)) {
        free(best_arrival); free(best_path); free(best_walk_meters); free(best_walk_seconds); free(best_last_trip); free(on_trip); free(ordered); return option_count;
    }
    for (int i = 0; i < states; ++i) {
        best_arrival[i] = INT_MAX; best_path[i] = -1; best_walk_meters[i] = best_walk_seconds[i] = 0; best_last_trip[i] = -1;
    }
    for (int stop = 0; stop < transit_stop_count; ++stop) {
        int node = transit_stops[stop].stop_node;
        if (node < 0 || distance_seconds[node] == INT_MAX) continue;
        int meters = distance_meters[node] + snapped_origin_walk_meters + transit_stops[stop].snap_meters;
        int seconds = distance_seconds[node] + (int)ceil(snapped_origin_walk_meters / WALK_SPEED_MPS) +
                      (int)ceil(transit_stops[stop].snap_meters / WALK_SPEED_MPS);
        if (meters > MAX_INITIAL_WALK_METERS || seconds > MAX_INITIAL_WALK_SECONDS) continue;
        best_arrival[stop * 3] = now + seconds;
        best_walk_meters[stop * 3] = meters;
        best_walk_seconds[stop * 3] = seconds;
    }
    /* Board-stop access only needs a local 25-minute search. Use A* for the
       separate walk-only destination option instead of exhausting the city graph. */
    if (run_street_walk_astar(origin_node, destination_node)) {
        int32_t dest_seconds = distance_seconds[destination_node];
        int32_t extra = (int32_t)ceil(snapped_origin_walk_meters / WALK_SPEED_MPS);
        int32_t end_extra = (int32_t)ceil(transit_stops[destination_stop].snap_meters / WALK_SPEED_MPS);
        walk_path_meters = snapped_origin_walk_meters + distance_meters[destination_node] + transit_stops[destination_stop].snap_meters;
        walk_path_seconds = extra + dest_seconds + end_extra;
        options[option_count++] = (BmtcOption){.kind = 0, .arrival = now + walk_path_seconds,
            .walk_meters = walk_path_meters, .walk_seconds = extra + dest_seconds, .leg_count = 0};
        int count = 0;
        for (int node = destination_node; node >= 0 && count < street_node_count; node = previous_node[node]) {
            reverse_path[count++] = node;
            if (node == origin_node) break;
        }
        if (count && reverse_path[count - 1] == origin_node) {
            for (int i = 0; i < count; ++i) origin_walk_path[i] = reverse_path[count - i - 1];
            origin_walk_path_count = count;
        }
    }
    /* Keep recovery choices practical relative to walking. A bus journey may
       take up to 1.5x the walk-only time (with 15 min of slack for access and
       waiting), but never more than four hours. If walking is unavailable,
       the absolute four-hour ceiling still prevents overnight timetable trips. */
    int64_t bus_time_budget = MAX_BUS_JOURNEY_SECONDS;
    if (walk_path_seconds > 0) {
        int64_t relative_budget = (int64_t)walk_path_seconds * 3 / 2;
        int64_t slack_budget = (int64_t)walk_path_seconds + BUS_WALK_TIME_MARGIN_SECONDS;
        if (slack_budget > relative_budget) relative_budget = slack_budget;
        if (relative_budget < bus_time_budget) bus_time_budget = relative_budget;
    }
    int32_t latest_practical_arrival = now + (int32_t)bus_time_budget;
    if (connection_count) {
        memcpy(ordered, input, (size_t)connection_count * sizeof(*ordered));
        qsort(ordered, (size_t)connection_count, sizeof(*ordered), connection_order);
    }
    for (int ci = 0; ci < connection_count; ++ci) {
        const BmtcConnection *c = &ordered[ci];
        if (c->arrival > latest_practical_arrival) continue;
        if (c->from_stop < 0 || c->from_stop >= transit_stop_count || c->to_stop < 0 || c->to_stop >= transit_stop_count ||
            c->trip_run < 0 || c->trip_run >= trip_run_count || c->arrival < c->departure || c->departure < now) continue;
        for (int rides = 1; rides <= 2; ++rides) {
            int trip_state = c->trip_run * 3 + rides;
            int can_board = 0;
            int previous_state = c->from_stop * 3 + rides - 1;
            if (best_arrival[previous_state] <= c->departure &&
                (rides == 1 || best_last_trip[previous_state] != c->trip_run)) can_board = 1;
            if (can_board && !on_trip[trip_state].reachable) {
                on_trip[trip_state] = (OnTrip){1, best_path[previous_state], c->from_stop, c->departure,
                    best_walk_meters[previous_state], best_walk_seconds[previous_state]};
            }
            if (!on_trip[trip_state].reachable) continue;
            int target_state = c->to_stop * 3 + rides;
            if (c->arrival >= best_arrival[target_state]) continue;
            int32_t path = add_label((PathLabel){1, on_trip[trip_state].path, c->trip_index, c->trip_run, c->route_index,
                on_trip[trip_state].board, c->to_stop, on_trip[trip_state].departure, c->arrival});
            if (path < 0) continue;
            best_arrival[target_state] = c->arrival; best_path[target_state] = path; best_last_trip[target_state] = c->trip_run;
            best_walk_meters[target_state] = on_trip[trip_state].walk_meters;
            best_walk_seconds[target_state] = on_trip[trip_state].walk_seconds;
        }
    }
    int32_t direct = best_arrival[destination_stop * 3 + 1];
    int32_t transfer = best_arrival[destination_stop * 3 + 2];
    int insert = option_count;
    if (direct != INT_MAX && direct <= latest_practical_arrival && (insert < BMTC_MAX_OPTIONS)) set_bus_option(insert, destination_stop, 1, best_path, best_arrival, best_walk_meters, best_walk_seconds);
    if (transfer != INT_MAX && transfer <= latest_practical_arrival && (option_count < BMTC_MAX_OPTIONS)) set_bus_option(option_count, destination_stop, 2, best_path, best_arrival, best_walk_meters, best_walk_seconds);
    /* Walk-only always remains available; sort the displayed choices by total arrival. */
    for (int i = 0; i < option_count; ++i) for (int j = i + 1; j < option_count; ++j)
        if (options[j].arrival < options[i].arrival) { BmtcOption swap = options[i]; options[i] = options[j]; options[j] = swap; }
    free(best_arrival); free(best_path); free(best_walk_meters); free(best_walk_seconds); free(best_last_trip); free(on_trip); free(ordered);
    return option_count;
}

int bmtc_option_count(void) { return option_count; }
int bmtc_option_field(int option, int field, int leg)
{
    if (option < 0 || option >= option_count || leg < 0 || leg > 1) return -1;
    const BmtcOption *o = &options[option];
    switch (field) {
        case BMTC_FIELD_KIND: return o->kind;
        case BMTC_FIELD_ARRIVAL: return o->arrival;
        case BMTC_FIELD_WALK_METERS: return o->walk_meters;
        case BMTC_FIELD_WALK_SECONDS: return o->walk_seconds;
        case BMTC_FIELD_LEG_COUNT: return o->leg_count;
        case BMTC_FIELD_TRIP: return o->trip[leg];
        case BMTC_FIELD_ROUTE: return o->route[leg];
        case BMTC_FIELD_BOARD_STOP: return o->board_stop[leg];
        case BMTC_FIELD_ALIGHT_STOP: return o->alight_stop[leg];
        case BMTC_FIELD_DEPARTURE: return o->departure[leg];
        case BMTC_FIELD_LEG_ARRIVAL: return o->leg_arrival[leg];
        default: return -1;
    }
}

int bmtc_walk_path_count(void) { return origin_walk_path_count; }
int bmtc_walk_path_node(int index) { return index >= 0 && index < origin_walk_path_count ? origin_walk_path[index] : -1; }
int bmtc_walk_route_to_stop(int stop)
{
    origin_walk_path_count = 0; walk_path_meters = walk_path_seconds = 0;
    if (stop < 0 || stop >= transit_stop_count || origin_node < 0) return 0;
    int target = transit_stops[stop].stop_node;
    if (target < 0 || !run_street_dijkstra_until(origin_node, BMTC_WALK, target, -1) || distance_seconds[target] == INT_MAX) return 0;
    double dx = x_meters(origin_lat_e6, origin_lon_e6) - x_meters(street_nodes[origin_node].lat, street_nodes[origin_node].lon);
    double dy = y_meters(origin_lat_e6, origin_lon_e6) - y_meters(street_nodes[origin_node].lat, street_nodes[origin_node].lon);
    int snap_m = (int)ceil(sqrt(dx * dx + dy * dy));
    walk_path_meters = snap_m + distance_meters[target] + transit_stops[stop].snap_meters;
    walk_path_seconds = (int)ceil(snap_m / WALK_SPEED_MPS) + distance_seconds[target] +
                        (int)ceil(transit_stops[stop].snap_meters / WALK_SPEED_MPS);
    int count = 0;
    for (int node = target; node >= 0 && count < street_node_count; node = previous_node[node]) {
        reverse_path[count++] = node;
        if (node == origin_node) break;
    }
    if (!count || reverse_path[count - 1] != origin_node) return 0;
    for (int i = 0; i < count; ++i) origin_walk_path[i] = reverse_path[count - i - 1];
    origin_walk_path_count = count;
    return 1;
}
int bmtc_walk_path_meters(void) { return walk_path_meters; }
int bmtc_walk_path_seconds(void) { return walk_path_seconds; }
int bmtc_road_node_lat_e6(int node) { return node >= 0 && node < street_node_count ? street_nodes[node].lat : 0; }
int bmtc_road_node_lon_e6(int node) { return node >= 0 && node < street_node_count ? street_nodes[node].lon : 0; }
int bmtc_stop_count(void) { return transit_stop_count; }
int bmtc_stop_road_node(int stop) { return stop >= 0 && stop < transit_stop_count ? transit_stops[stop].stop_node : -1; }

int bmtc_close_road(int edge, int closed)
{
    if (edge < 0 || edge >= street_edge_count) return 0;
    street_edges[edge].closed = closed != 0;
    return 1;
}

void bmtc_clear_road_closures(void)
{
    if (closure_edges) memset(closure_edges, 0, (size_t)street_edge_count);
    for (int i = 0; i < street_edge_count; ++i) street_edges[i].closed = 0;
    closure_path_count = 0;
}

int bmtc_closure_path_count(void) { return closure_path_count; }
int bmtc_closure_path_node(int index) { return index >= 0 && index < closure_path_count ? closure_path[index] : -1; }

static int close_edge_pair(int edge_id)
{
    StreetEdge *edge = &street_edges[edge_id];
    if (!(edge->flags & BMTC_BUS)) return 0;
    edge->closed = 1; closure_edges[edge_id] = 1;
    for (int e = street_nodes[edge->to].first_edge; e >= 0; e = street_edges[e].next)
        if (street_edges[e].to == edge->from && (street_edges[e].flags & BMTC_BUS)) { street_edges[e].closed = 1; closure_edges[e] = 1; }
    return 1;
}

int bmtc_block_road_between(double lat1, double lon1, double lat2, double lon2)
{
    bmtc_clear_road_closures();
    int from = nearest_bus_node((int32_t)llround(lat1 * 1e6), (int32_t)llround(lon1 * 1e6), 600);
    int to = nearest_bus_node((int32_t)llround(lat2 * 1e6), (int32_t)llround(lon2 * 1e6), 600);
    if (from < 0 || to < 0 || !run_street_dijkstra_until(from, BMTC_BUS, to, -1) || distance_seconds[to] == INT_MAX) return 0;
    int count = 0;
    for (int n = to; n >= 0 && count < street_node_count; n = previous_node[n]) { reverse_path[count++] = n; if (n == from) break; }
    if (!count || reverse_path[count - 1] != from) return 0;
    for (int i = 0; i < count; ++i) closure_path[i] = reverse_path[count - i - 1];
    closure_path_count = count;
    for (int i = 1; i < count; ++i) {
        int from_node = closure_path[i - 1], to_node = closure_path[i];
        for (int e = street_nodes[from_node].first_edge; e >= 0; e = street_edges[e].next)
            if (street_edges[e].to == to_node) close_edge_pair(e);
    }
    return 1;
}

int bmtc_bus_route_between(double lat1, double lon1, double lat2, double lon2)
{
    bus_route_minutes = 0; bus_route_path_count = 0;
    int from = nearest_bus_node((int32_t)llround(lat1 * 1e6), (int32_t)llround(lon1 * 1e6), 600);
    int to = nearest_bus_node((int32_t)llround(lat2 * 1e6), (int32_t)llround(lon2 * 1e6), 600);
    if (from < 0 || to < 0 || !run_street_dijkstra_until(from, BMTC_BUS, to, -1) || distance_seconds[to] == INT_MAX) return 0;
    bus_route_minutes = (distance_seconds[to] + 59) / 60;
    int count = 0;
    for (int node = to; node >= 0 && count < street_node_count; node = previous_node[node]) { reverse_path[count++] = node; if (node == from) break; }
    if (!count || reverse_path[count - 1] != from) return 0;
    for (int i = 0; i < count; ++i) bus_route_path[i] = reverse_path[count - i - 1];
    bus_route_path_count = count;
    return 1;
}

int bmtc_bus_route(int from_stop, int to_stop)
{
    bus_route_minutes = 0; bus_route_path_count = 0;
    if (from_stop < 0 || from_stop >= transit_stop_count || to_stop < 0 || to_stop >= transit_stop_count) return 0;
    int from = transit_stops[from_stop].stop_node, to = transit_stops[to_stop].stop_node;
    if (from < 0 || to < 0 || !run_street_dijkstra_until(from, BMTC_BUS, to, -1) || distance_seconds[to] == INT_MAX) return 0;
    bus_route_minutes = (distance_seconds[to] + 59) / 60;
    int count = 0;
    for (int node = to; node >= 0 && count < street_node_count; node = previous_node[node]) {
        reverse_path[count++] = node;
        if (node == from) break;
    }
    if (count && reverse_path[count - 1] == from) {
        for (int i = 0; i < count; ++i) bus_route_path[i] = reverse_path[count - i - 1];
        bus_route_path_count = count;
    }
    return 1;
}

int bmtc_bus_route_minutes(void) { return bus_route_minutes; }
int bmtc_bus_route_path_count(void) { return bus_route_path_count; }
int bmtc_bus_route_path_node(int index) { return index >= 0 && index < bus_route_path_count ? bus_route_path[index] : -1; }
