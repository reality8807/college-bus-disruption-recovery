#include "campus.h"
#include "live.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { INPUT_OK, INPUT_INVALID, INPUT_END } Input;

static Input read_line(const char *prompt, char *line, int size)
{
    fputs(prompt, stdout);
    fflush(stdout);
    if (!fgets(line, size, stdin))
        return INPUT_END;
    if (!strchr(line, '\n')) {
        int ch = getchar();
        if (ch != '\n' && ch != EOF) {
            do {
                ch = getchar();
            } while (ch != '\n' && ch != EOF);
            puts("Input is too long.");
            return INPUT_INVALID;
        }
    }
    char *start = line;
    while (isspace((unsigned char)*start))
        ++start;
    char *end = start + strlen(start);
    while (end > start && isspace((unsigned char)end[-1]))
        --end;
    *end = '\0';
    memmove(line, start, (size_t)(end - start) + 1);
    return INPUT_OK;
}

static Input read_number(const char *prompt, int min, int max, int *out)
{
    char line[128];
    Input input = read_line(prompt, line, sizeof line);
    if (input != INPUT_OK)
        return input;
    char *end;
    errno = 0;
    long number = strtol(line, &end, 10);
    if (end == line || *end || errno == ERANGE || number < min || number > max) {
        printf("Enter a whole number from %d to %d.\n", min, max);
        return INPUT_INVALID;
    }
    *out = (int)number;
    return INPUT_OK;
}

static const char *wait_text(WaitReason reason)
{
    return reason == NO_USABLE_PICKUP ? "no usable bus serves the pickup" :
                                       "all eligible buses are full";
}

static const char *priority_text(Priority priority)
{
    return priority == PRIORITY ? "Priority" : "Standard";
}

static void show_path(const Graph *graph, const int *stops, int count, int minutes)
{
    for (int i = 0; i < count; ++i)
        printf("%s%s", i ? " -> " : "", graph->stops[stops[i]]);
    printf(" (%d min)\n", minutes);
}

static void show_bus_path(const Graph *graph, BusStatus status, const BusRoute *route)
{
    switch (status) {
    case BUS_USABLE:
        show_path(graph, route->stops, route->count, route->minutes);
        break;
    case BUS_BLOCKED:
        puts("Unavailable (a required leg is unreachable)");
        break;
    case BUS_CANCELLED:
        puts("Cancelled");
        break;
    }
}

static void show_buses(const Campus *campus)
{
    for (int i = 0; i < campus->state.bus_count; ++i) {
        const Bus *bus = &campus->state.buses[i];
        printf("Bus %d | %d/%d seats booked\n", bus->id, campus_bus_load(campus, bus->id),
               bus->capacity);
        fputs("  Scheduled pickups: ", stdout);
        for (int j = 0; j < bus->pickup_count; ++j)
            printf("%s%s", j ? ", " : "", campus->graph.stops[bus->pickups[j]]);
        putchar('\n');
        fputs("  Route: ", stdout);
        show_bus_path(&campus->graph, campus_bus_status(bus), &bus->route);
    }
}

static void show_student(const Campus *campus, const Student *student)
{
    printf("  %d %s | %s | pickup %s | ", student->id, student->name,
           priority_text(student->priority), campus->graph.stops[student->pickup]);
    if (student->bus_id)
        printf("booked on Bus %d\n", student->bus_id);
    else
        printf("waiting (%s)\n", wait_text(campus_wait_reason(campus, student)));
}

static void show_waiting(const Campus *campus)
{
    for (int lane = PRIORITY; lane < WAIT_LANES; ++lane) {
        printf("%s waiting list\n", priority_text((Priority)lane));
        int ref = campus->state.waiting[lane].head;
        if (!ref)
            puts("  Empty");
        while (ref) {
            const Student *student = &campus->state.students[ref - 1];
            show_student(campus, student);
            ref = student->next_waiting;
        }
    }
}

static void show_stats(const Graph *graph, const RoutingStats *stats)
{
    printf("Fibonacci heap | insert %u | extract_min %u | decrease_key %u\n",
           stats->inserts, stats->extracts, stats->decreases);
    for (int i = 0; i < stats->event_count; ++i) {
        const DecreaseEvent *event = &stats->events[i];
        printf("  decrease_key %s: %d -> %d min (tentative)\n",
               graph->stops[event->stop], event->old_minutes, event->new_minutes);
    }
    if (stats->decreases > (unsigned)stats->event_count)
        printf("  %u additional decreases\n", stats->decreases - (unsigned)stats->event_count);
}

static void show_incident(const Campus *campus, const IncidentResult *incident)
{
    if (!incident->bus_count)
        puts("No bus routes changed.");
    for (int i = 0; i < incident->bus_count; ++i) {
        const BusChange *change = &incident->buses[i];
        printf("Bus %d\n  Before: ", change->bus_id);
        show_bus_path(&campus->graph, change->before_status, &change->before_route);
        fputs("  After:  ", stdout);
        show_bus_path(&campus->graph, change->after_status, &change->after_route);
        if (change->before_status == BUS_USABLE && change->after_status == BUS_USABLE)
            printf("  Travel time change: %+d min\n",
                   change->after_route.minutes - change->before_route.minutes);
    }
    puts("Affected students");
    if (!incident->student_count)
        puts("  None");
    for (int i = 0; i < incident->student_count; ++i) {
        const StudentChange *change = &incident->students[i];
        const Student *student = campus_find_student(campus, change->student_id);
        printf("  %d %s (%s): ", student->id, student->name, priority_text(student->priority));
        if (change->before_bus == change->after_bus && change->after_bus) {
            printf("keeps seat on Bus %d\n", change->after_bus);
            continue;
        }
        if (change->before_bus)
            printf("Bus %d -> ", change->before_bus);
        if (change->after_bus)
            printf("booked on Bus %d\n", change->after_bus);
        else
            printf("waiting (%s)\n", wait_text(change->wait_reason));
    }
}

static void show_stops(const Graph *graph)
{
    for (int i = 0; i < graph->stop_count; ++i)
        printf("  %d. %s\n", i + 1, graph->stops[i]);
}

static void register_request(Campus *campus)
{
    int id, pickup, priority;
    char name[NAME_SIZE + 1];
    if (read_number("Student ID: ", 1, INT_MAX, &id) != INPUT_OK ||
        read_line("Student name: ", name, sizeof name) != INPUT_OK)
        return;
    show_stops(&campus->graph);
    if (read_number("Pickup stop number: ", 1, campus->graph.stop_count, &pickup) != INPUT_OK ||
        read_number("Priority (1 priority, 2 standard): ", 1, 2, &priority) != INPUT_OK)
        return;
    CampusResult result = campus_request(campus, id, name, pickup - 1,
                                         priority == 1 ? PRIORITY : STANDARD);
    switch (result) {
    case CAMPUS_OK:
        show_student(campus, campus_find_student(campus, id));
        break;
    case CAMPUS_DUPLICATE:
        puts("A student with that ID already has a request.");
        break;
    case CAMPUS_LIMIT:
        puts("The demo student limit has been reached.");
        break;
    default:
        puts("Invalid request. Enter a name of 1 to 63 characters and a pickup other than Campus.");
    }
}

static void lookup_student(const Campus *campus)
{
    int id;
    if (read_number("Student ID: ", 1, INT_MAX, &id) != INPUT_OK)
        return;
    const Student *student = campus_find_student(campus, id);
    if (student)
        show_student(campus, student);
    else
        puts("Student not found.");
}

static void close_road(Campus *campus)
{
    const Graph *graph = &campus->graph;
    for (int i = 0; i < graph->road_count; ++i) {
        const Road *road = &graph->roads[i];
        printf("  %d. %s -> %s (%d min)%s\n", i + 1, graph->stops[road->from],
               graph->stops[road->to], road->minutes, campus->state.closed[i] ? " [closed]" : "");
    }
    int road;
    if (read_number("Road to close: ", 1, graph->road_count, &road) != INPUT_OK)
        return;
    IncidentResult incident;
    CampusResult result = campus_close_road(campus, road - 1, &incident);
    if (result == CAMPUS_ALREADY_APPLIED) {
        puts("That road is already closed.");
        return;
    }
    if (result != CAMPUS_OK) {
        puts("Unknown road.");
        return;
    }
    show_incident(campus, &incident);
    show_stats(graph, &incident.routing);
}

static void cancel_bus(Campus *campus)
{
    show_buses(campus);
    int id;
    if (read_number("Bus ID to cancel: ", 1, INT_MAX, &id) != INPUT_OK)
        return;
    IncidentResult incident;
    CampusResult result = campus_cancel_bus(campus, id, &incident);
    if (result == CAMPUS_OK)
        show_incident(campus, &incident);
    else if (result == CAMPUS_ALREADY_APPLIED)
        puts("That bus is already cancelled.");
    else
        puts("Unknown bus ID.");
}

static void find_route(const Campus *campus)
{
    int from, to;
    const Graph *graph = &campus->graph;
    show_stops(graph);
    if (read_number("Starting stop: ", 1, graph->stop_count, &from) != INPUT_OK ||
        read_number("Destination stop: ", 1, graph->stop_count, &to) != INPUT_OK)
        return;
    RoutingStats stats = {0};
    RouteResult route = graph_route(graph, campus->state.closed, from - 1, to - 1, &stats);
    if (route.reachable)
        show_path(graph, route.stops, route.count, route.minutes);
    else
        puts("No open path between those stops.");
    show_stats(graph, &stats);
}

int main(int argc, char **argv)
{
    static Campus campus;
    campus_reset(&campus);
    if (argc == 2 && strcmp(argv[1], "--live") == 0)
        return run_live_dashboard(&campus);
    if (argc != 1) {
        fputs("Usage: campus-bus [--live]\n", stderr);
        return EXIT_FAILURE;
    }
    puts("College Bus Disruption Recovery");
    for (;;) {
        puts("\n1. View buses and routes    2. View waiting lists"
             "\n3. Register seat request    4. Find student"
             "\n5. Close a road             6. Cancel a bus"
             "\n7. Undo last change         8. Reset demo"
             "\n9. Find shortest path       0. Exit");
        int choice;
        Input input = read_number("Choice: ", 0, 9, &choice);
        if (input == INPUT_END || (input == INPUT_OK && choice == 0))
            return 0;
        if (input != INPUT_OK)
            continue;
        switch (choice) {
        case 1: show_buses(&campus); break;
        case 2: show_waiting(&campus); break;
        case 3: register_request(&campus); break;
        case 4: lookup_student(&campus); break;
        case 5: close_road(&campus); break;
        case 6: cancel_bus(&campus); break;
        case 7:
            if (campus_undo(&campus)) {
                puts("Previous state restored.");
                show_buses(&campus);
                show_waiting(&campus);
            } else {
                puts("There are no changes to undo.");
            }
            break;
        case 8:
            campus_reset(&campus);
            puts("Demo reset.");
            break;
        case 9: find_route(&campus); break;
        }
    }
}
