#include "live.h"

#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <string.h>

enum { PANEL_LINES = 16, LINE_SIZE = 240, COMMAND_SIZE = 160 };
enum { DEMO_CLOSE_MS = 5000, DEMO_CANCEL_MS = 12000 };

typedef struct {
    Campus *campus;
    ULONGLONG demo_start;
    int demo_step;
    char command[COMMAND_SIZE];
    size_t length, cursor;
    char panel[PANEL_LINES][LINE_SIZE];
    int panel_count;
} Dashboard;

typedef struct {
    char text[12000];
    size_t length;
    int row, bottom, columns;
} Frame;

static const char *bus_status_text(BusStatus status)
{
    switch (status) {
    case BUS_USABLE: return "READY";
    case BUS_BLOCKED: return "BLOCKED";
    case BUS_CANCELLED: return "CANCELLED";
    }
    return "";
}

static const char *waiting_text(WaitReason reason)
{
    return reason == NO_USABLE_PICKUP ? "no usable pickup" : "eligible buses full";
}

static void panel_line(Dashboard *view, const char *format, ...)
{
    if (view->panel_count == PANEL_LINES)
        return;
    va_list args;
    va_start(args, format);
    vsnprintf(view->panel[view->panel_count++], LINE_SIZE, format, args);
    va_end(args);
}

static void path_text(char path[LINE_SIZE], const Graph *graph, const int *stops, int count)
{
    size_t length = 0;
    path[0] = '\0';
    for (int i = 0; i < count; ++i) {
        size_t room = LINE_SIZE - length;
        int written = snprintf(path + length, room, "%s%s", i ? " > " : "",
                               graph->stops[stops[i]]);
        if (written < 0 || (size_t)written >= room)
            break;
        length += (size_t)written;
    }
}

static void show_student(Dashboard *view, const Student *student)
{
    if (!student) {
        panel_line(view, "Student not found.");
        return;
    }
    const Campus *campus = view->campus;
    const char *stop = campus->graph.stops[student->pickup];
    if (student->bus_id)
        panel_line(view, "%d %s | %s | Bus %d", student->id, student->name, stop,
                   student->bus_id);
    else
        panel_line(view, "%d %s | %s | waiting (%s)", student->id, student->name, stop,
                   waiting_text(campus_wait_reason(campus, student)));
}

static void show_heap(Dashboard *view, const RoutingStats *stats)
{
    panel_line(view, "Fibonacci heap  insert %u / extract %u / decrease %u",
               stats->inserts, stats->extracts, stats->decreases);
    if (stats->event_count) {
        const DecreaseEvent *event = &stats->events[0];
        panel_line(view, "decrease_key %s: %d -> %d min",
                   view->campus->graph.stops[event->stop], event->old_minutes, event->new_minutes);
    }
}

static void apply_incident(Dashboard *view, bool closing, int id)
{
    Campus *campus = view->campus;
    IncidentResult incident;
    CampusResult result = closing ? campus_close_road(campus, id - 1, &incident)
                                  : campus_cancel_bus(campus, id, &incident);
    if (result != CAMPUS_OK) {
        panel_line(view, "%s", result == CAMPUS_ALREADY_APPLIED ? "Incident already applied." :
                   closing ? "Unknown road ID. Type roads for IDs." : "Unknown bus ID.");
        return;
    }
    if (closing) {
        const Road *road = &campus->graph.roads[id - 1];
        panel_line(view, "Road closed: %s > %s", campus->graph.stops[road->from],
                   campus->graph.stops[road->to]);
    } else {
        panel_line(view, "Bus %d cancelled.", id);
    }
    for (int i = 0; i < incident.bus_count; ++i) {
        const BusChange *bus = &incident.buses[i];
        if (bus->after_status == BUS_USABLE)
            panel_line(view, "Bus %d: %d -> %d min", bus->bus_id, bus->before_route.minutes,
                       bus->after_route.minutes);
        else
            panel_line(view, "Bus %d: %s", bus->bus_id, bus_status_text(bus->after_status));
    }
    if (closing)
        show_heap(view, &incident.routing);
    for (int i = 0; i < incident.student_count; ++i) {
        const StudentChange *change = &incident.students[i];
        const Student *student = campus_find_student(campus, change->student_id);
        if (change->after_bus)
            panel_line(view, "%s %s Bus %d.", student->name,
                       change->before_bus == change->after_bus ? "keeps seat on" : "booked on",
                       change->after_bus);
        else
            panel_line(view, "%s waiting (%s).", student->name, waiting_text(change->wait_reason));
    }
}

static char *token(char **input)
{
    *input += strspn(*input, " \t");
    char *start = *input;
    *input += strcspn(*input, " \t");
    if (**input) {
        **input = '\0';
        ++*input;
    }
    return start;
}

static int positive_id(char **input)
{
    char *word = token(input), *end;
    errno = 0;
    long value = strtol(word, &end, 10);
    return end != word && !*end && errno != ERANGE && value > 0 && value <= INT_MAX
        ? (int)value : 0;
}

static void book(Dashboard *view, char *args)
{
    int id = positive_id(&args), stop = positive_id(&args);
    char *priority = token(&args);
    bool high = strcmp(priority, "P") == 0 || strcmp(priority, "p") == 0;
    bool standard = strcmp(priority, "S") == 0 || strcmp(priority, "s") == 0;
    args += strspn(args, " \t");
    CampusResult result = CAMPUS_INVALID;
    if (high || standard)
        result = campus_request(view->campus, id, args, stop - 1, high ? PRIORITY : STANDARD);
    switch (result) {
    case CAMPUS_OK: show_student(view, campus_find_student(view->campus, id)); break;
    case CAMPUS_DUPLICATE: panel_line(view, "That student ID already has a request."); break;
    case CAMPUS_LIMIT: panel_line(view, "Student limit reached."); break;
    default: panel_line(view, "Use book ID STOP P|S NAME. Type stops for pickup IDs."); break;
    }
}

static void show_roads(Dashboard *view)
{
    const Campus *campus = view->campus;
    const Graph *graph = &campus->graph;
    for (int i = 0; i < graph->road_count; ++i) {
        const Road *road = &graph->roads[i];
        panel_line(view, "%d  %s > %s  %d min%s", i + 1, graph->stops[road->from],
                   graph->stops[road->to], road->minutes, campus->state.closed[i] ? " [closed]" : "");
    }
}

static void show_route(Dashboard *view, char *args)
{
    const Campus *campus = view->campus;
    int from = positive_id(&args), to = positive_id(&args);
    if (!from || !to || from > campus->graph.stop_count || to > campus->graph.stop_count ||
        *token(&args)) {
        panel_line(view, "Use route FROM TO. Type stops for IDs.");
        return;
    }
    RoutingStats stats = {0};
    RouteResult route = graph_route(&campus->graph, campus->state.closed, from - 1, to - 1, &stats);
    if (route.reachable) {
        char path[LINE_SIZE];
        path_text(path, &campus->graph, route.stops, route.count);
        panel_line(view, "%d min  %s", route.minutes, path);
    } else {
        panel_line(view, "No open path between those stops.");
    }
    show_heap(view, &stats);
}

static bool execute(Dashboard *view, ULONGLONG now)
{
    char *args = view->command;
    const char *command = token(&args);
    if (!*command)
        return true;
    view->panel_count = 0;
    Campus *campus = view->campus;
    args += strspn(args, " \t");

    if (!strcmp(command, "close") || !strcmp(command, "cancel") || !strcmp(command, "find")) {
        int id = positive_id(&args);
        if (!id || *token(&args))
            panel_line(view, "Use %s ID.", command);
        else if (!strcmp(command, "find"))
            show_student(view, campus_find_student(campus, id));
        else
            apply_incident(view, !strcmp(command, "close"), id);
    } else if (!strcmp(command, "book")) {
        book(view, args);
    } else if (!strcmp(command, "route")) {
        show_route(view, args);
    } else if (*args) {
        panel_line(view, "Unexpected arguments. Type help for commands.");
    } else if (!strcmp(command, "quit")) {
        return false;
    } else if (!strcmp(command, "help")) {
        panel_line(view, "roads | close ID | cancel ID | stops | book ID STOP P|S NAME");
        panel_line(view, "find ID | route FROM TO | waiting | undo | reset | demo | stop | quit");
        panel_line(view, "Enter runs a command. Arrows move the cursor. Esc clears the line.");
    } else if (!strcmp(command, "roads")) {
        show_roads(view);
    } else if (!strcmp(command, "stops")) {
        for (int i = 0; i < campus->graph.stop_count; ++i)
            panel_line(view, "%d  %s", i + 1, campus->graph.stops[i]);
    } else if (!strcmp(command, "waiting")) {
        for (int lane = PRIORITY; lane < WAIT_LANES; ++lane) {
            panel_line(view, "%s waiting", lane == PRIORITY ? "Priority" : "Standard");
            for (int ref = campus->state.waiting[lane].head; ref;) {
                const Student *student = &campus->state.students[ref - 1];
                show_student(view, student);
                ref = student->next_waiting;
            }
        }
    } else if (!strcmp(command, "demo")) {
        view->demo_start = now;
        view->demo_step = 1;
        panel_line(view, "Timed demo started. You can keep typing during both incidents.");
    } else if (!strcmp(command, "stop")) {
        view->demo_step = 0;
        panel_line(view, "Pending demo incidents stopped.");
    } else if (!strcmp(command, "undo")) {
        view->demo_step = 0;
        panel_line(view, "%s", campus_undo(campus) ? "Previous state restored." : "Nothing to undo.");
    } else if (!strcmp(command, "reset")) {
        view->demo_step = 0;
        campus_reset(campus);
        panel_line(view, "Demo reset.");
    } else {
        panel_line(view, "Unknown command. Type help for commands.");
    }
    return true;
}

static void frame_write(Frame *frame, const char *format, ...)
{
    size_t room = sizeof frame->text - frame->length;
    va_list args;
    va_start(args, format);
    int written = vsnprintf(frame->text + frame->length, room, format, args);
    va_end(args);
    if (written >= 0)
        frame->length += (size_t)written < room ? (size_t)written : room - 1;
}

static void frame_line(Frame *frame, const char *color, const char *format, ...)
{
    if (frame->row > frame->bottom)
        return;
    char line[LINE_SIZE];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    frame_write(frame, "\x1b[%d;1H%s%.*s\x1b[0m\x1b[K", frame->row++, color,
                frame->columns, line);
}

static bool draw(HANDLE out, const Dashboard *view, ULONGLONG now)
{
    CONSOLE_SCREEN_BUFFER_INFO console;
    if (!GetConsoleScreenBufferInfo(out, &console))
        return false;
    int height = console.srWindow.Bottom - console.srWindow.Top + 1;
    int width = console.srWindow.Right - console.srWindow.Left + 1;
    if (height < 3 || width < 5)
        return true;
    Frame frame = {.row = 1, .bottom = height - 2, .columns = width - 1};
    const Campus *campus = view->campus;
    SYSTEMTIME clock;
    GetLocalTime(&clock);
    frame_line(&frame, "\x1b[1;36m", "CAMPUS BUS CONTROL  /  LIVE                       %02u:%02u:%02u",
               (unsigned)clock.wHour, (unsigned)clock.wMinute, (unsigned)clock.wSecond);
    if (view->demo_step) {
        ULONGLONG due = view->demo_step == 1 ? DEMO_CLOSE_MS : DEMO_CANCEL_MS;
        ULONGLONG elapsed = now - view->demo_start;
        unsigned seconds = elapsed < due ? (unsigned)((due - elapsed + 999) / 1000) : 0;
        frame_line(&frame, "\x1b[33m", "SIMULATION  %s in %u s  |  stop to disarm",
                   view->demo_step == 1 ? "road closure" : "bus cancellation", seconds);
    } else {
        frame_line(&frame, "", "SIMULATION  Idle  |  type demo to schedule two incidents");
    }
    for (int i = 0; i < campus->state.bus_count; ++i) {
        const Bus *bus = &campus->state.buses[i];
        BusStatus status = campus_bus_status(bus);
        frame_line(&frame, status == BUS_USABLE ? "\x1b[32m" : "\x1b[31m",
                   "BUS %d  %-9s  %d/%d booked", bus->id, bus_status_text(status),
                   campus_bus_load(campus, bus->id), bus->capacity);
        if (status == BUS_USABLE) {
            char path[LINE_SIZE];
            path_text(path, &campus->graph, bus->route.stops, bus->route.count);
            frame_line(&frame, "", "  %d min  %s", bus->route.minutes, path);
        }
    }
    int waiting[WAIT_LANES] = {0};
    for (int i = 0; i < campus->state.student_count; ++i) {
        const Student *student = &campus->state.students[i];
        if (!student->bus_id)
            ++waiting[student->priority];
    }
    frame_line(&frame, "\x1b[33m", "WAITING  %d priority / %d standard  |  Undo depth %d",
               waiting[PRIORITY], waiting[STANDARD], campus->history_count);
    frame_line(&frame, "\x1b[1;36m", "ACTIVITY");
    for (int i = 0; i < view->panel_count; ++i)
        frame_line(&frame, "", "  %s", view->panel[i]);
    frame_write(&frame, "\x1b[%d;1H\x1b[J", frame.row);
    frame.row = height - 1;
    frame.bottom = height;
    frame_line(&frame, "", "help  roads  close ID  cancel ID  undo  reset  demo  quit");

    /* Keep the insertion point visible even when the command exceeds the window. */
    size_t visible = (size_t)(width - 3);
    size_t start = view->cursor >= visible ? view->cursor - visible + 1 : 0;
    frame_line(&frame, "", "> %.*s", (int)visible, view->command + start);
    frame_write(&frame, "\x1b[%d;%zuH", height, 3 + view->cursor - start);
    DWORD written;
    return WriteConsoleA(out, frame.text, (DWORD)frame.length, &written, NULL) &&
           written == frame.length;
}

static bool handle_key(Dashboard *view, const KEY_EVENT_RECORD *key, ULONGLONG now)
{
    if (!key->bKeyDown)
        return true;
    if (key->uChar.UnicodeChar == 3 || (key->wVirtualKeyCode == 'C' &&
        (key->dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED))))
        return false;
    for (WORD repeat = 0; repeat < key->wRepeatCount; ++repeat) {
        size_t *cursor = &view->cursor, *length = &view->length;
        char *command = view->command;
        switch (key->wVirtualKeyCode) {
        case VK_RETURN:
            if (!execute(view, now))
                return false;
            /* Fall through to clear the submitted command. */
        case VK_ESCAPE: *cursor = *length = 0; command[0] = '\0'; break;
        case VK_LEFT: if (*cursor) --*cursor; break;
        case VK_RIGHT: if (*cursor < *length) ++*cursor; break;
        case VK_HOME: *cursor = 0; break;
        case VK_END: *cursor = *length; break;
        case VK_BACK:
            if (!*cursor)
                break;
            --*cursor;
            /* Fall through to delete at the new insertion point. */
        case VK_DELETE:
            if (*cursor < *length) {
                memmove(command + *cursor, command + *cursor + 1, *length - *cursor);
                --*length;
            }
            break;
        default:
            if (key->uChar.UnicodeChar >= 32 && key->uChar.UnicodeChar <= 126 &&
                *length < COMMAND_SIZE - 1) {
                memmove(command + *cursor + 1, command + *cursor, *length - *cursor + 1);
                command[(*cursor)++] = (char)key->uChar.UnicodeChar;
                ++*length;
            }
            break;
        }
    }
    return true;
}

static void tick(Dashboard *view, ULONGLONG now)
{
    if (view->demo_step == 1 && now - view->demo_start >= DEMO_CLOSE_MS) {
        view->panel_count = 0;
        apply_incident(view, true, 1);
        view->demo_step = 2;
    }
    if (view->demo_step == 2 && now - view->demo_start >= DEMO_CANCEL_MS) {
        view->panel_count = 0;
        apply_incident(view, false, 1);
        view->demo_step = 0;
    }
}

static bool write_sequence(HANDLE out, const char *sequence)
{
    DWORD written;
    DWORD length = (DWORD)strlen(sequence);
    return WriteConsoleA(out, sequence, length, &written, NULL) && written == length;
}

int run_live_dashboard(Campus *campus)
{
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD input_mode, output_mode;
    if (!GetConsoleMode(in, &input_mode) || !GetConsoleMode(out, &output_mode) ||
        !SetConsoleMode(out, output_mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
        fputs("Live mode requires an interactive Windows terminal. Run without --live for the menu.\n",
              stderr);
        return EXIT_FAILURE;
    }
    DWORD disabled = ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT |
                     ENABLE_QUICK_EDIT_MODE | ENABLE_MOUSE_INPUT | ENABLE_VIRTUAL_TERMINAL_INPUT;
    bool ok = SetConsoleMode(in, (input_mode & ~disabled) | ENABLE_EXTENDED_FLAGS | ENABLE_WINDOW_INPUT);
    bool alternate = ok && write_sequence(out, "\x1b[?1049h");
    ok = alternate;

    Dashboard view = {.campus = campus};
    panel_line(&view, "Type demo and press Enter to watch a closure and cancellation.");
    while (ok) {
        ULONGLONG now = GetTickCount64();
        tick(&view, now);
        ok = draw(out, &view, now);
        if (!ok)
            break;

        DWORD wait = WaitForSingleObject(in, 1000);
        if (wait == WAIT_TIMEOUT)
            continue;
        INPUT_RECORD records[32];
        DWORD count;
        if (wait != WAIT_OBJECT_0 || !ReadConsoleInputW(in, records, 32, &count)) {
            ok = false;
            break;
        }
        bool running = true;
        now = GetTickCount64();
        for (DWORD i = 0; i < count && running; ++i)
            if (records[i].EventType == KEY_EVENT)
                running = handle_key(&view, &records[i].Event.KeyEvent, now);
        if (!running)
            break;
    }

    if (alternate)
        write_sequence(out, "\x1b[0m\x1b[?1049l");
    SetConsoleMode(in, input_mode);
    SetConsoleMode(out, output_mode);
    if (!ok)
        fputs("Live dashboard could not continue. Run without --live for the menu.\n", stderr);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

#else

int run_live_dashboard(Campus *campus)
{
    (void)campus;
    fputs("Live mode is available in a Windows terminal. Run without --live for the menu.\n", stderr);
    return EXIT_FAILURE;
}

#endif
