#ifndef CAMPUS_H
#define CAMPUS_H

#include "routing.h"

enum {
    MAX_BUSES = 8, MAX_PICKUPS = 8, MAX_STUDENTS = 128, NAME_SIZE = 64,
    HASH_SLOTS = 257, HISTORY_LIMIT = 16,
    MAX_TRIP_STOPS = 1 + (MAX_PICKUPS + 1) * (MAX_STOPS - 1)
};

typedef enum { PRIORITY, STANDARD, WAIT_LANES } Priority;
typedef enum { BUS_USABLE, BUS_BLOCKED, BUS_CANCELLED } BusStatus;
typedef enum { NO_WAIT, NO_USABLE_PICKUP, ALL_ELIGIBLE_FULL } WaitReason;
typedef enum {
    CAMPUS_OK, CAMPUS_INVALID, CAMPUS_DUPLICATE, CAMPUS_LIMIT,
    CAMPUS_ALREADY_APPLIED
} CampusResult;

typedef struct {
    int count, minutes;
    int stops[MAX_TRIP_STOPS];
    int remaining[MAX_PICKUPS]; /* Minutes to campus from each scheduled pickup. */
} BusRoute;

typedef struct {
    int id, depot, capacity, pickup_count;
    int pickups[MAX_PICKUPS];
    bool cancelled;
    BusRoute route;
} Bus;

typedef struct {
    int id, pickup, bus_id;
    Priority priority;
    char name[NAME_SIZE];
    int next_waiting; /* One-based student index, or zero at the end. */
} Student;

typedef struct {
    int head, tail; /* One-based student indices, or zero for an empty queue. */
} WaitQueue;

typedef struct {
    bool closed[MAX_ROADS];
    Bus buses[MAX_BUSES];
    Student students[MAX_STUDENTS]; /* Append order is original request order. */
    int student_index[HASH_SLOTS];
    WaitQueue waiting[WAIT_LANES];
    int bus_count, student_count;
} CampusState;

typedef struct {
    Graph graph;
    int destination;
    CampusState state;
    CampusState history[HISTORY_LIMIT];
    int history_count;
} Campus;

typedef struct {
    int bus_id;
    BusStatus before_status, after_status;
    BusRoute before_route, after_route;
} BusChange;

typedef struct {
    int student_id, before_bus, after_bus;
    WaitReason wait_reason;
} StudentChange;

typedef struct {
    BusChange buses[MAX_BUSES];
    StudentChange students[MAX_STUDENTS];
    int bus_count, student_count;
    RoutingStats routing;
} IncidentResult;

void campus_reset(Campus *campus);
void campus_reset_extended(Campus *campus);
void campus_reset_radial(Campus *campus);
void campus_reset_demo(Campus *campus);
CampusResult campus_request(Campus *campus, int id, const char *name,
                            int pickup, Priority priority);
/* Road IDs are zero-based graph indices. Incident output is optional. */
CampusResult campus_set_road_closed(Campus *campus, int road, bool closed,
                                    IncidentResult *result);
CampusResult campus_close_road(Campus *campus, int road, IncidentResult *result);
CampusResult campus_cancel_bus(Campus *campus, int bus_id, IncidentResult *result);
CampusResult campus_set_bus_cancelled(Campus *campus, int bus_id, bool cancelled,
                                      IncidentResult *result);
bool campus_undo(Campus *campus);

const Student *campus_find_student(const Campus *campus, int id);
BusStatus campus_bus_status(const Bus *bus);
int campus_bus_load(const Campus *campus, int bus_id);
WaitReason campus_wait_reason(const Campus *campus, const Student *student);

#endif
