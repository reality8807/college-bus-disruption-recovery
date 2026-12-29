#include "campus.h"

#include <limits.h>
#include <string.h>

static int hash_slot(const CampusState *state, int id)
{
    int slot = id % HASH_SLOTS;
    while (state->student_index[slot] &&
           state->students[state->student_index[slot] - 1].id != id)
        slot = (slot + 1) % HASH_SLOTS;
    return slot;
}

const Student *campus_find_student(const Campus *campus, int id)
{
    if (id <= 0)
        return NULL;
    const CampusState *state = &campus->state;
    int ref = state->student_index[hash_slot(state, id)];
    return ref ? &state->students[ref - 1] : NULL;
}

static int bus_index(const CampusState *state, int id)
{
    for (int i = 0; i < state->bus_count; ++i)
        if (state->buses[i].id == id)
            return i;
    return -1;
}

static int pickup_index(const Bus *bus, int stop)
{
    for (int i = 0; i < bus->pickup_count; ++i)
        if (bus->pickups[i] == stop)
            return i;
    return -1;
}

BusStatus campus_bus_status(const Bus *bus)
{
    if (bus->cancelled)
        return BUS_CANCELLED;
    return bus->route.count ? BUS_USABLE : BUS_BLOCKED;
}

int campus_bus_load(const Campus *campus, int bus_id)
{
    int load = 0;
    if (bus_id > 0)
        for (int i = 0; i < campus->state.student_count; ++i)
            load += campus->state.students[i].bus_id == bus_id;
    return load;
}

static WaitReason wait_reason(const CampusState *state, const Student *student)
{
    if (student->bus_id)
        return NO_WAIT;
    for (int i = 0; i < state->bus_count; ++i) {
        const Bus *bus = &state->buses[i];
        if (campus_bus_status(bus) == BUS_USABLE &&
            pickup_index(bus, student->pickup) >= 0)
            return ALL_ELIGIBLE_FULL;
    }
    return NO_USABLE_PICKUP;
}

WaitReason campus_wait_reason(const Campus *campus, const Student *student)
{
    return wait_reason(&campus->state, student);
}

static BusRoute calculate_route(const Campus *campus, const Bus *bus, RoutingStats *stats)
{
    BusRoute route = {.count = 1, .stops = {bus->depot}};
    int from = bus->depot;
    for (int i = 0; i <= bus->pickup_count; ++i) {
        int to = i < bus->pickup_count ? bus->pickups[i] : campus->destination;
        RouteResult leg = graph_route(&campus->graph, campus->state.closed, from, to, stats);
        if (!leg.reachable)
            return (BusRoute){0};
        for (int j = 1; j < leg.count; ++j)
            route.stops[route.count++] = leg.stops[j];
        route.minutes += leg.minutes;
        if (i < bus->pickup_count)
            route.remaining[i] = route.minutes;
        from = to;
    }
    for (int i = 0; i < bus->pickup_count; ++i)
        route.remaining[i] = route.minutes - route.remaining[i];
    return route;
}

static void route_active_buses(Campus *campus, RoutingStats *stats)
{
    for (int i = 0; i < campus->state.bus_count; ++i) {
        Bus *bus = &campus->state.buses[i];
        if (!bus->cancelled)
            bus->route = calculate_route(campus, bus, stats);
    }
}

static void enqueue(CampusState *state, int ref)
{
    Student *student = &state->students[ref - 1];
    WaitQueue *queue = &state->waiting[student->priority];
    if (queue->tail)
        state->students[queue->tail - 1].next_waiting = ref;
    else
        queue->head = ref;
    queue->tail = ref;
    student->next_waiting = 0;
}

static int choose_bus(const CampusState *state, int stop, const int loads[MAX_BUSES])
{
    int best = -1, best_minutes = INT_MAX;
    for (int i = 0; i < state->bus_count; ++i) {
        const Bus *bus = &state->buses[i];
        int pickup = pickup_index(bus, stop);
        if (campus_bus_status(bus) != BUS_USABLE || pickup < 0 || loads[i] >= bus->capacity)
            continue;
        int minutes = bus->route.remaining[pickup];
        if (best < 0 || minutes < best_minutes ||
            (minutes == best_minutes && bus->id < state->buses[best].id)) {
            best = i;
            best_minutes = minutes;
        }
    }
    return best;
}

static void recover_seats(CampusState *state)
{
    int loads[MAX_BUSES] = {0};
    memset(state->waiting, 0, sizeof state->waiting);
    /* Rebuild lanes in original request order, including newly displaced riders. */
    for (int i = 0; i < state->student_count; ++i) {
        Student *student = &state->students[i];
        student->next_waiting = 0;
        int bus = bus_index(state, student->bus_id);
        if (bus >= 0 && campus_bus_status(&state->buses[bus]) == BUS_USABLE) {
            ++loads[bus];
        } else {
            student->bus_id = 0;
            enqueue(state, i + 1);
        }
    }
    for (int lane = PRIORITY; lane < WAIT_LANES; ++lane) {
        int ref = state->waiting[lane].head;
        state->waiting[lane] = (WaitQueue){0};
        while (ref) {
            Student *student = &state->students[ref - 1];
            int next = student->next_waiting;
            int bus = choose_bus(state, student->pickup, loads);
            if (bus >= 0) {
                student->bus_id = state->buses[bus].id;
                student->next_waiting = 0;
                ++loads[bus];
            } else {
                enqueue(state, ref);
            }
            ref = next;
        }
    }
}

static const CampusState *save_snapshot(Campus *campus)
{
    if (campus->history_count == HISTORY_LIMIT) {
        memmove(campus->history, campus->history + 1,
                (HISTORY_LIMIT - 1) * sizeof campus->history[0]);
        --campus->history_count;
    }
    CampusState *snapshot = &campus->history[campus->history_count++];
    *snapshot = campus->state;
    return snapshot;
}

bool campus_undo(Campus *campus)
{
    if (!campus->history_count)
        return false;
    campus->state = campus->history[--campus->history_count];
    return true;
}

CampusResult campus_request(Campus *campus, int id, const char *name,
                            int pickup, Priority priority)
{
    if (id <= 0 || !name || !*name || strlen(name) >= NAME_SIZE ||
        pickup < 0 || pickup >= campus->graph.stop_count || pickup == campus->destination ||
        (priority != PRIORITY && priority != STANDARD))
        return CAMPUS_INVALID;
    CampusState *state = &campus->state;
    int slot = hash_slot(state, id);
    if (state->student_index[slot])
        return CAMPUS_DUPLICATE;
    if (state->student_count == MAX_STUDENTS)
        return CAMPUS_LIMIT;

    Student request = {.id = id, .pickup = pickup, .priority = priority};
    strcpy(request.name, name);
    save_snapshot(campus);
    state->students[state->student_count++] = request;
    state->student_index[slot] = state->student_count;
    recover_seats(state);
    return CAMPUS_OK;
}

static bool route_changed(const Bus *before, const Bus *after)
{
    BusStatus status = campus_bus_status(before);
    if (status != campus_bus_status(after))
        return true;
    if (status != BUS_USABLE)
        return false;
    const BusRoute *a = &before->route, *b = &after->route;
    return a->minutes != b->minutes || a->count != b->count ||
           memcmp(a->stops, b->stops, (size_t)a->count * sizeof a->stops[0]) ||
           memcmp(a->remaining, b->remaining,
                  (size_t)before->pickup_count * sizeof a->remaining[0]);
}

static void describe_incident(const CampusState *before, const CampusState *after,
                              IncidentResult *result)
{
    bool changed[MAX_BUSES] = {0};
    for (int i = 0; i < after->bus_count; ++i) {
        const Bus *old = &before->buses[i], *new_bus = &after->buses[i];
        changed[i] = route_changed(old, new_bus);
        if (changed[i])
            result->buses[result->bus_count++] = (BusChange){
                old->id, campus_bus_status(old), campus_bus_status(new_bus),
                old->route, new_bus->route
            };
    }
    for (int i = 0; i < after->student_count; ++i) {
        const Student *old = &before->students[i], *new_student = &after->students[i];
        int bus = bus_index(before, old->bus_id);
        WaitReason reason = wait_reason(after, new_student);
        if (old->bus_id != new_student->bus_id || (bus >= 0 && changed[bus]) ||
            wait_reason(before, old) != reason)
            result->students[result->student_count++] =
                (StudentChange){old->id, old->bus_id, new_student->bus_id, reason};
    }
}

CampusResult campus_set_road_closed(Campus *campus, int road, bool closed,
                                    IncidentResult *result)
{
    if (road < 0 || road >= campus->graph.road_count)
        return CAMPUS_INVALID;
    if (campus->state.closed[road] == closed)
        return CAMPUS_ALREADY_APPLIED;

    const CampusState *before = save_snapshot(campus);
    if (result)
        *result = (IncidentResult){0};
    campus->state.closed[road] = closed;
    route_active_buses(campus, result ? &result->routing : NULL);
    recover_seats(&campus->state);
    if (result)
        describe_incident(before, &campus->state, result);
    return CAMPUS_OK;
}

CampusResult campus_close_road(Campus *campus, int road, IncidentResult *result)
{
    return campus_set_road_closed(campus, road, true, result);
}

CampusResult campus_set_bus_cancelled(Campus *campus, int bus_id, bool cancelled,
                                      IncidentResult *result)
{
    int i = bus_index(&campus->state, bus_id);
    if (i < 0)
        return CAMPUS_INVALID;
    Bus *bus = &campus->state.buses[i];
    if (bus->cancelled == cancelled)
        return CAMPUS_ALREADY_APPLIED;

    const CampusState *before = save_snapshot(campus);
    bus->cancelled = cancelled;
    if (result)
        *result = (IncidentResult){0};
    if (!cancelled)
        bus->route = calculate_route(campus, bus, result ? &result->routing : NULL);
    recover_seats(&campus->state);
    if (result)
        describe_incident(before, &campus->state, result);
    return CAMPUS_OK;
}

CampusResult campus_cancel_bus(Campus *campus, int bus_id, IncidentResult *result)
{
    return campus_set_bus_cancelled(campus, bus_id, true, result);
}

void campus_reset(Campus *campus)
{
    campus->graph = (Graph){0};
    campus->state = (CampusState){0};
    campus->history_count = 0;
    Graph *graph = &campus->graph;
    int west = graph_add_stop(graph, "West Depot");
    int east = graph_add_stop(graph, "East Depot");
    int library = graph_add_stop(graph, "Library");
    int market = graph_add_stop(graph, "Market");
    int junction = graph_add_stop(graph, "Junction");
    int destination = graph_add_stop(graph, "Campus");
    campus->destination = destination;

    graph_add_road(graph, library, destination, 4);
    graph_add_road(graph, west, library, 2);
    graph_add_road(graph, east, library, 3);
    graph_add_road(graph, library, market, 2);
    graph_add_road(graph, library, junction, 6);
    graph_add_road(graph, market, destination, 5);
    graph_add_road(graph, market, junction, 1);
    graph_add_road(graph, junction, destination, 2);

    CampusState *state = &campus->state;
    state->bus_count = 2;
    state->buses[0] = (Bus){.id = 1, .depot = west, .capacity = 2,
                            .pickup_count = 1, .pickups = {library}};
    state->buses[1] = (Bus){.id = 2, .depot = east, .capacity = 2,
                            .pickup_count = 1, .pickups = {library}};
    route_active_buses(campus, NULL);
    campus_request(campus, 101, "Sam", library, STANDARD);
    campus_request(campus, 102, "Priya", library, PRIORITY);
    campus_request(campus, 103, "Mira", library, STANDARD);
    campus->history_count = 0;
}

void campus_reset_extended(Campus *campus)
{
    enum {
        WEST, NORTH, EAST, SOUTH, OAK, SPORTS, TECH, PINE,
        LIBRARY, MARKET, JUNCTION, SOUTH_GATE, DESTINATION
    };
    static const char *const stops[] = {
        "West Depot", "North Depot", "East Depot", "South Depot", "Oak Hall",
        "Sports Centre", "Tech Park", "Pine Hall", "Library", "Market",
        "Junction", "South Gate", "Campus"
    };
    static const Road roads[] = {
        {LIBRARY, DESTINATION, 7, 0},
        {WEST, OAK, 3, 0}, {NORTH, SPORTS, 3, 0},
        {EAST, TECH, 3, 0}, {SOUTH, PINE, 3, 0},
        {OAK, LIBRARY, 3, 0}, {SPORTS, LIBRARY, 4, 0},
        {TECH, JUNCTION, 3, 0}, {PINE, SOUTH_GATE, 3, 0},
        {SOUTH_GATE, DESTINATION, 6, 0}, {LIBRARY, MARKET, 3, 0},
        {MARKET, JUNCTION, 2, 0}, {JUNCTION, DESTINATION, 4, 0},
        {OAK, MARKET, 5, 0}, {MARKET, DESTINATION, 8, 0},
        {SPORTS, MARKET, 5, 0}, {TECH, MARKET, 5, 0},
        {PINE, JUNCTION, 6, 0}, {SOUTH_GATE, JUNCTION, 4, 0},
        {LIBRARY, JUNCTION, 9, 0}
    };
    static const Bus fleet[] = {
        {.id = 1, .depot = WEST, .capacity = 5, .pickup_count = 2, .pickups = {OAK, LIBRARY}},
        {.id = 2, .depot = NORTH, .capacity = 5, .pickup_count = 2, .pickups = {SPORTS, LIBRARY}},
        {.id = 3, .depot = EAST, .capacity = 5, .pickup_count = 2, .pickups = {TECH, JUNCTION}},
        {.id = 4, .depot = SOUTH, .capacity = 5, .pickup_count = 2, .pickups = {PINE, SOUTH_GATE}},
        {.id = 5, .depot = WEST, .capacity = 4, .pickup_count = 2, .pickups = {OAK, MARKET}}
    };
    static const struct {
        const char *name;
        int pickup;
        Priority priority;
    } requests[] = {
        {"Asha", OAK, PRIORITY}, {"Dev", LIBRARY, STANDARD},
        {"Isha", LIBRARY, PRIORITY}, {"Kabir", LIBRARY, STANDARD},
        {"Leena", LIBRARY, PRIORITY}, {"Manav", LIBRARY, STANDARD},
        {"Neha", LIBRARY, STANDARD}, {"Omar", SPORTS, STANDARD},
        {"Pari", TECH, STANDARD}, {"Ravi", TECH, PRIORITY},
        {"Sara", JUNCTION, STANDARD}, {"Tara", TECH, STANDARD},
        {"Uma", JUNCTION, STANDARD}, {"Vikram", PINE, STANDARD},
        {"Zoya", SOUTH_GATE, PRIORITY}, {"Anil", PINE, STANDARD},
        {"Diya", SOUTH_GATE, STANDARD}, {"Farah", PINE, STANDARD},
        {"Gita", MARKET, PRIORITY}, {"Hari", MARKET, STANDARD},
        {"Jaya", OAK, STANDARD}, {"Kiran", TECH, STANDARD},
        {"Meera", EAST, PRIORITY}
    };

    campus->graph = (Graph){0};
    campus->state = (CampusState){0};
    campus->destination = DESTINATION;
    campus->history_count = 0;
    for (size_t i = 0; i < sizeof stops / sizeof stops[0]; ++i)
        graph_add_stop(&campus->graph, stops[i]);
    for (size_t i = 0; i < sizeof roads / sizeof roads[0]; ++i)
        graph_add_road(&campus->graph, roads[i].from, roads[i].to, roads[i].minutes);
    memcpy(campus->state.buses, fleet, sizeof fleet);
    campus->state.bus_count = (int)(sizeof fleet / sizeof fleet[0]);
    route_active_buses(campus, NULL);
    for (size_t i = 0; i < sizeof requests / sizeof requests[0]; ++i)
        campus_request(campus, 201 + (int)i, requests[i].name, requests[i].pickup,
                       requests[i].priority);
    campus->history_count = 0;
}

void campus_reset_radial(Campus *campus)
{
    enum {
        NORTH, EAST, SOUTH, WEST, NORTHWEST, SOUTHEAST,
        LIBRARY, SCIENCE, TECH, ARENA, SOUTH_GATE, PINE, MARKET, OAK, DESTINATION
    };
    static const char *const stops[] = {
        "North Depot", "East Depot", "South Depot", "West Depot",
        "Northwest Depot", "Southeast Depot", "Library", "Science Centre",
        "Tech Park", "Arena", "South Gate", "Pine Hall", "Market", "Oak Hall", "Campus"
    };
    static const Road roads[] = {
        {LIBRARY, DESTINATION, 7, 0},
        {NORTH, LIBRARY, 3, 0}, {EAST, TECH, 3, 0}, {SOUTH, SOUTH_GATE, 3, 0},
        {WEST, MARKET, 3, 0}, {NORTHWEST, OAK, 3, 0}, {SOUTHEAST, ARENA, 3, 0},
        {LIBRARY, SCIENCE, 3, 0}, {SCIENCE, TECH, 3, 0}, {TECH, ARENA, 3, 0},
        {ARENA, SOUTH_GATE, 3, 0}, {SOUTH_GATE, PINE, 3, 0},
        {PINE, MARKET, 3, 0}, {MARKET, OAK, 3, 0}, {OAK, LIBRARY, 3, 0},
        {SCIENCE, DESTINATION, 5, 0}, {TECH, DESTINATION, 7, 0},
        {ARENA, DESTINATION, 6, 0}, {SOUTH_GATE, DESTINATION, 8, 0},
        {PINE, DESTINATION, 5, 0}, {MARKET, DESTINATION, 7, 0}, {OAK, DESTINATION, 5, 0},
        {NORTH, SCIENCE, 6, 0}, {EAST, ARENA, 6, 0},
        {SOUTH, PINE, 6, 0}, {WEST, OAK, 6, 0}
    };
    static const Bus fleet[] = {
        {.id = 1, .depot = NORTH, .capacity = 5, .pickup_count = 2, .pickups = {LIBRARY, SCIENCE}},
        {.id = 2, .depot = EAST, .capacity = 5, .pickup_count = 2, .pickups = {TECH, ARENA}},
        {.id = 3, .depot = SOUTH, .capacity = 5, .pickup_count = 2, .pickups = {SOUTH_GATE, PINE}},
        {.id = 4, .depot = WEST, .capacity = 5, .pickup_count = 2, .pickups = {MARKET, OAK}},
        {.id = 5, .depot = NORTHWEST, .capacity = 5, .pickup_count = 2, .pickups = {OAK, LIBRARY}},
        {.id = 6, .depot = SOUTHEAST, .capacity = 5, .pickup_count = 2, .pickups = {ARENA, SOUTH_GATE}}
    };
    static const struct {
        const char *name;
        int pickup;
        Priority priority;
    } requests[] = {
        {"Asha", SCIENCE, STANDARD}, {"Dev", SCIENCE, STANDARD},
        {"Isha", SCIENCE, PRIORITY}, {"Kabir", LIBRARY, STANDARD},
        {"Leena", LIBRARY, PRIORITY}, {"Manav", LIBRARY, STANDARD},
        {"Neha", LIBRARY, STANDARD}, {"Omar", OAK, STANDARD},
        {"Pari", TECH, STANDARD}, {"Ravi", TECH, PRIORITY},
        {"Sara", TECH, STANDARD}, {"Tara", TECH, STANDARD},
        {"Uma", TECH, STANDARD}, {"Vikram", ARENA, STANDARD},
        {"Zoya", ARENA, PRIORITY}, {"Anil", SOUTH_GATE, STANDARD},
        {"Diya", SOUTH_GATE, STANDARD}, {"Farah", PINE, STANDARD},
        {"Gita", PINE, PRIORITY}, {"Hari", PINE, STANDARD},
        {"Jaya", MARKET, STANDARD}, {"Kiran", MARKET, STANDARD},
        {"Meera", MARKET, PRIORITY}, {"Nila", OAK, STANDARD},
        {"Rohan", TECH, STANDARD}, {"Sana", NORTHWEST, PRIORITY}
    };

    campus->graph = (Graph){0};
    campus->state = (CampusState){0};
    campus->destination = DESTINATION;
    campus->history_count = 0;
    for (size_t i = 0; i < sizeof stops / sizeof stops[0]; ++i)
        graph_add_stop(&campus->graph, stops[i]);
    for (size_t i = 0; i < sizeof roads / sizeof roads[0]; ++i)
        graph_add_road(&campus->graph, roads[i].from, roads[i].to, roads[i].minutes);
    memcpy(campus->state.buses, fleet, sizeof fleet);
    campus->state.bus_count = (int)(sizeof fleet / sizeof fleet[0]);
    route_active_buses(campus, NULL);
    for (size_t i = 0; i < sizeof requests / sizeof requests[0]; ++i)
        campus_request(campus, 301 + (int)i, requests[i].name, requests[i].pickup,
                       requests[i].priority);
    campus->history_count = 0;
}

void campus_reset_demo(Campus *campus)
{
    enum {
        WEST, NORTH, SOUTH, EAST, LIBRARY, NORTH_HALL, SOUTH_GATE,
        TECH, MARKET, JUNCTION, EAST_PARK, DESTINATION
    };
    static const char *const stops[] = {
        "West Depot", "North Depot", "South Depot", "East Depot",
        "Library", "North Hall", "South Gate", "Tech Park",
        "Market", "Junction", "East Park", "Campus"
    };
    static const Road roads[] = {
        {LIBRARY, DESTINATION, 7, 0},
        {WEST, LIBRARY, 3, 0}, {NORTH, NORTH_HALL, 3, 0},
        {SOUTH, SOUTH_GATE, 3, 0}, {EAST, TECH, 3, 0},
        {NORTH_HALL, LIBRARY, 4, 0}, {SOUTH_GATE, LIBRARY, 4, 0},
        {TECH, DESTINATION, 6, 0},
        {LIBRARY, MARKET, 3, 0}, {LIBRARY, JUNCTION, 9, 0},
        {MARKET, JUNCTION, 2, 0}, {JUNCTION, DESTINATION, 4, 0},
        {MARKET, DESTINATION, 8, 0}, {NORTH_HALL, DESTINATION, 8, 0},
        {TECH, EAST_PARK, 3, 0},
        {EAST_PARK, DESTINATION, 5, 0}
    };
    static const Bus fleet[] = {
        {.id = 1, .depot = WEST, .capacity = 4, .pickup_count = 1, .pickups = {LIBRARY}},
        {.id = 2, .depot = NORTH, .capacity = 3, .pickup_count = 2, .pickups = {NORTH_HALL, LIBRARY}},
        {.id = 3, .depot = SOUTH, .capacity = 3, .pickup_count = 2, .pickups = {SOUTH_GATE, LIBRARY}},
        {.id = 4, .depot = EAST, .capacity = 3, .pickup_count = 1, .pickups = {TECH}}
    };
    static const struct {
        const char *name;
        int pickup;
        Priority priority;
    } requests[] = {
        {"Ravi", LIBRARY, STANDARD}, {"Maya", LIBRARY, STANDARD},
        {"Isha", LIBRARY, PRIORITY}, {"Leena", LIBRARY, PRIORITY},
        {"Asha", NORTH_HALL, STANDARD}, {"Dev", NORTH_HALL, STANDARD},
        {"Neha", SOUTH_GATE, STANDARD}, {"Omar", SOUTH_GATE, STANDARD},
        {"Pari", TECH, STANDARD}, {"Sara", TECH, STANDARD}, {"Tara", TECH, STANDARD}
    };

    campus->graph = (Graph){0};
    campus->state = (CampusState){0};
    campus->destination = DESTINATION;
    campus->history_count = 0;
    for (size_t i = 0; i < sizeof stops / sizeof stops[0]; ++i)
        graph_add_stop(&campus->graph, stops[i]);
    for (size_t i = 0; i < sizeof roads / sizeof roads[0]; ++i)
        graph_add_road(&campus->graph, roads[i].from, roads[i].to, roads[i].minutes);
    memcpy(campus->state.buses, fleet, sizeof fleet);
    campus->state.bus_count = (int)(sizeof fleet / sizeof fleet[0]);
    route_active_buses(campus, NULL);
    for (size_t i = 0; i < sizeof requests / sizeof requests[0]; ++i)
        campus_request(campus, 401 + (int)i, requests[i].name, requests[i].pickup,
                       requests[i].priority);
    campus->history_count = 0;
}
