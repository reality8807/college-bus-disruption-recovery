"use strict";

const $ = id => document.getElementById(id);
const each = (count, read) => Array.from({ length: count }, (_, index) => read(index));
const pathLabel = path => path.map(stop => stops[stop]).join(" → ");
const decoder = new TextDecoder();
const encoder = new TextEncoder();
let engine, stops, roads, buses, students;
let routePath = [], demoTimer = null;
let demoStarted = 0, demoStep = 0;
let lookupId = null, bookId = null;
let extended = true;

const quickPoints = [[.13,.25], [.13,.73], [.36,.49], [.59,.23], [.63,.74], [.86,.49]];
const extendedPoints = [
  [.09,.13], [.09,.34], [.09,.59], [.09,.82],
  [.30,.13], [.30,.34], [.30,.59], [.30,.82],
  [.53,.25], [.53,.49], [.73,.71], [.55,.86], [.91,.43]
];

function cString(pointer) {
  const bytes = new Uint8Array(engine.memory.buffer);
  return decoder.decode(bytes.subarray(pointer, bytes.indexOf(0, pointer)));
}

function readState() {
  roads = each(engine.web_road_count(), i => ({
    id: i, from: engine.web_road_from(i), to: engine.web_road_to(i),
    minutes: engine.web_road_minutes(i), closed: Boolean(engine.web_road_closed(i))
  }));
  buses = each(engine.web_bus_count(), i => ({
    id: engine.web_bus_id(i), status: engine.web_bus_status(i),
    seats: engine.web_bus_load(i), capacity: engine.web_bus_capacity(i),
    minutes: engine.web_bus_minutes(i),
    path: each(engine.web_bus_route_count(i), j => engine.web_bus_route_stop(i, j)),
    pickups: each(engine.web_bus_pickup_count(i), j => engine.web_bus_pickup(i, j))
  }));
  students = each(engine.web_student_count(), i => ({
    id: engine.web_student_id(i), name: cString(engine.web_student_name(i)),
    pickup: engine.web_student_pickup(i), bus: engine.web_student_bus(i),
    priority: Boolean(engine.web_student_priority(i)), reason: engine.web_student_wait(i)
  }));
}

function element(tag, text, className) {
  const node = document.createElement(tag);
  node.textContent = text;
  if (className) node.className = className;
  return node;
}

function options(id, rows, fallback) {
  const select = $(id);
  const previous = select.value;
  select.replaceChildren(...rows.map(([value, label, disabled = false]) => {
    const option = new Option(label, value);
    option.disabled = disabled;
    return option;
  }));
  const eligible = value => Array.from(select.options).some(option =>
    option.value === String(value) && !option.disabled);
  if (eligible(previous)) select.value = previous;
  else if (eligible(fallback)) select.value = String(fallback);
  else select.selectedIndex = Array.from(select.options).findIndex(option => !option.disabled);
}

function describeStudent(student) {
  const assignment = student.bus ? `Bus ${student.bus}` : student.reason === 1 ?
    "Waiting · no usable bus serves this pickup" : "Waiting · eligible buses are full";
  return `#${student.id} ${student.name} · ${stops[student.pickup]} · ${assignment}`;
}

function renderRiders() {
  const groups = [
    ["Booked", student => student.bus],
    ["Priority waiting", student => !student.bus && student.priority],
    ["Standard waiting", student => !student.bus && !student.priority]
  ];
  $("riders").replaceChildren(...groups.map(([title, matches]) => {
    const group = element("section", "");
    const members = students.filter(matches);
    group.append(element("h4", `${title} (${members.length})`));
    if (!members.length) group.append(element("p", "None", "empty"));
    else {
      const list = element("ul", "");
      for (const student of members) list.append(element("li", describeStudent(student)));
      group.append(list);
    }
    return group;
  }));
  refreshStudent("lookup-result", lookupId);
  refreshStudent("book-result", bookId);
}

function refreshStudent(target, id) {
  if (id === null) return;
  const index = engine.web_find(id);
  $(target).textContent = index < 0 ? `No student found for ID ${id}.` : describeStudent(students[index]);
}

function render() {
  readState();
  const ready = buses.filter(bus => bus.status === 0);
  const sum = (items, key) => items.reduce((total, item) => total + item[key], 0);
  $("ready").textContent = `${ready.length}/${buses.length}`;
  $("booked").textContent = `${sum(ready, "seats")}/${sum(ready, "capacity")}`;
  $("queued").textContent = students.filter(student => !student.bus).length;
  $("closed").textContent = roads.filter(road => road.closed).length;
  $("depth").textContent = `(${engine.web_history()})`;
  $("undo").disabled = engine.web_history() === 0;
  options("road", roads.map(r => [r.id, `${stops[r.from]} → ${stops[r.to]} · ${r.minutes} min${r.closed ? " · closed" : ""}`, r.closed]), 0);
  options("bus", buses.map(b => [b.id, `Bus ${b.id}${b.status === 2 ? " · cancelled" : ""}`, b.status === 2]), 1);
  $("close-form").querySelector("button").disabled = $("road").selectedIndex < 0;
  $("cancel-form").querySelector("button").disabled = $("bus").selectedIndex < 0;
  $("fleet").replaceChildren(...buses.map(bus => {
    const card = element("article", "", "bus");
    const heading = element("div", "", "bus-head");
    heading.append(element("strong", `Bus ${bus.id}`),
      element("span", ["Ready", "Blocked", "Cancelled"][bus.status], bus.status ? "status issue" : "status"));
    card.append(heading, element("small", `${bus.seats}/${bus.capacity} seats · Pickup ${pathLabel(bus.pickups)}`));
    if (!bus.status) card.append(element("p", `${pathLabel(bus.path)} · ${bus.minutes} min`));
    else if (bus.status === 1) card.append(element("p", "A scheduled leg is unreachable."));
    return card;
  }));
  renderRiders();
  drawMap();
}

function log(title, lines = []) {
  const row = element("li", "");
  row.append(element("strong", title));
  for (const line of lines) row.append(element("div", line));
  $("activity").prepend(row);
  if ($("activity").children.length > 16) $("activity").lastElementChild.remove();
}

function trace(source, title) {
  const counters = element("div", "", "trace-metrics");
  for (const [label, count] of [
    ["Insert", engine.web_inserts(source)], ["Extract min", engine.web_extracts(source)],
    ["Decrease key", engine.web_decreases(source)]
  ]) counters.append(element("span", `${label} · ${count}`));
  $("trace").replaceChildren(element("p", title, "empty"), counters,
    ...each(engine.web_trace_count(source), i => element("div",
      `${stops[engine.web_trace_stop(source, i)]}: ${engine.web_trace_before(source, i)} → ${engine.web_trace_after(source, i)} min`,
      "trace-event")));
}

function clearQuery() {
  routePath = [];
  $("route-result").textContent = "";
}

function incident(kind, id) {
  const previousBuses = buses;
  const previousStudents = new Map(students.map(student => [student.id, student]));
  const road = roads[id];
  const result = kind === "road" ? engine.web_close(id) : engine.web_cancel(id);
  const title = kind === "road" ? `${stops[road.from]} → ${stops[road.to]}` : `Bus ${id}`;
  if (result) {
    log(result === 4 ? `${title} · incident already applied` : "Incident could not be applied.");
    return;
  }
  clearQuery();
  render();
  const changes = [];
  for (const [index, bus] of buses.entries()) {
    const before = previousBuses[index];
    if (bus.status !== before.status) {
      changes.push(`Bus ${bus.id} is ${bus.status === 1 ? "blocked" : "cancelled"}.`);
    } else if (!bus.status && (pathLabel(bus.path) !== pathLabel(before.path) || bus.minutes !== before.minutes)) {
      changes.push(`Bus ${bus.id} detour · ${before.minutes} → ${bus.minutes} min.`);
    }
  }
  for (const student of students) {
    const before = previousStudents.get(student.id);
    if (student.bus === before.bus && student.reason === before.reason) continue;
    changes.push(student.bus ? `${student.name} rebooked on Bus ${student.bus}.` : describeStudent(student));
  }
  log(kind === "road" ? `Road closed · ${title}` : `${title} cancelled`, changes);
  if (kind === "road") trace(1, "Latest road closure · all recalculated legs");
}

function drawMap() {
  const canvas = $("map");
  const width = canvas.clientWidth, height = canvas.clientHeight;
  if (!width || !height || !buses) return;
  const scale = window.devicePixelRatio || 1;
  canvas.width = Math.round(width * scale);
  canvas.height = Math.round(height * scale);
  const ctx = canvas.getContext("2d");
  ctx.scale(scale, scale);
  const points = (extended ? extendedPoints : quickPoints)
    .map(([x, y]) => [width * x, height * y]);
  function hasLeg(path, from, to) {
    return path.some((stop, index) => stop === from && path[index + 1] === to);
  }
  for (const road of roads) {
    const [ax, ay] = points[road.from], [bx, by] = points[road.to];
    const angle = Math.atan2(by - ay, bx - ax);
    const x = bx - Math.cos(angle) * 12, y = by - Math.sin(angle) * 12;
    const queried = hasLeg(routePath, road.from, road.to);
    const active = buses.some(bus => !bus.status && hasLeg(bus.path, road.from, road.to));
    const color = road.closed ? "#ff8d86" : queried ? "#ffd07f" : active ? "#75f1b7" : "#647b8a";
    ctx.strokeStyle = ctx.fillStyle = color;
    ctx.lineWidth = active || queried ? 3 : 1.7;
    ctx.setLineDash(road.closed ? [5, 5] : []);
    ctx.beginPath();
    ctx.moveTo(ax, ay); ctx.lineTo(x, y); ctx.stroke();
    ctx.setLineDash([]);
    ctx.beginPath();
    ctx.moveTo(x, y);
    ctx.lineTo(x - 9 * Math.cos(angle - .42), y - 9 * Math.sin(angle - .42));
    ctx.lineTo(x - 9 * Math.cos(angle + .42), y - 9 * Math.sin(angle + .42));
    ctx.fill();
    // Offset weights from their own edges so crossing roads remain readable.
    const labelX = (ax + bx) / 2 + Math.sin(angle) * 16;
    const labelY = (ay + by) / 2 - Math.cos(angle) * 12;
    ctx.fillStyle = "#0c1923";
    ctx.fillRect(labelX - 13, labelY - 10, 26, 16);
    ctx.font = "600 12px monospace";
    ctx.textAlign = "center";
    ctx.fillStyle = color;
    ctx.fillText(`${road.minutes}m`, labelX, labelY + 2);
  }
  const below = extended ? [3, 7, 10, 11, 12] : [1, 4, 5];
  points.forEach(([x, y], i) => {
    ctx.beginPath(); ctx.arc(x, y, 8, 0, 2 * Math.PI);
    ctx.fillStyle = i === engine.web_destination() ? "#75f1b7" : "#132631";
    ctx.strokeStyle = "#75f1b7";
    ctx.lineWidth = 2;
    ctx.fill(); ctx.stroke();
    ctx.font = `700 ${width < 370 ? 11 : 13}px system-ui`;
    ctx.fillStyle = "#f3f8f7";
    ctx.textAlign = "center";
    ctx.fillText(stops[i], x, y + (below.includes(i) ? 27 : -17));
  });
  $("route-legend").hidden = !routePath.length;
}

function stopDemo(message) {
  if (demoTimer !== null) clearInterval(demoTimer);
  demoTimer = null;
  $("countdown").textContent = message;
  $("stop-demo").hidden = true;
  $("demo").disabled = false;
}

function tick() {
  const elapsed = performance.now() - demoStarted;
  if (demoStep === 0 && elapsed >= 5000) {
    incident("road", 0);
    demoStep = 1;
  }
  if (elapsed >= 12000) {
    incident("bus", 1);
    stopDemo("Timed demo complete.");
    return;
  }
  const label = demoStep === 0 ? "Road closure" : "Bus 1 cancellation";
  const due = demoStep === 0 ? 5000 : 12000;
  const message = `${label} in ${Math.ceil((due - elapsed) / 1000)} s`;
  if ($("countdown").textContent !== message) $("countdown").textContent = message;
}

function bind() {
  const onSubmit = (id, callback) => $(id).addEventListener("submit", event => {
    event.preventDefault();
    callback();
  });
  onSubmit("close-form", () => {
    if ($("road").selectedIndex >= 0) incident("road", Number($("road").value));
  });
  onSubmit("cancel-form", () => {
    if ($("bus").selectedIndex >= 0) incident("bus", Number($("bus").value));
  });
  onSubmit("lookup-form", () => {
    lookupId = Number($("lookup").value);
    refreshStudent("lookup-result", lookupId);
  });
  onSubmit("book-form", () => {
    const name = encoder.encode($("student-name").value.trim());
    bookId = null;
    if (!name.length || name.length > 63) {
      $("book-result").textContent = "Enter a name that uses 1 to 63 UTF-8 bytes.";
      return;
    }
    const buffer = new Uint8Array(engine.memory.buffer, engine.web_name(), 64);
    buffer.fill(0);
    buffer.set(name);
    const id = Number($("student-id").value);
    const result = engine.web_book(id, Number($("pickup").value), Number($("priority").value));
    if (result) {
      $("book-result").textContent = ["", "Invalid seat request.", "This student ID already has a request.",
        "The demo student limit has been reached."][result];
      return;
    }
    bookId = id;
    render();
    log("Seat request registered", [$("book-result").textContent]);
  });
  onSubmit("route-form", () => {
    const from = Number($("from").value), to = Number($("to").value);
    const reachable = engine.web_route(from, to);
    routePath = reachable ? each(engine.web_route_count(), i => engine.web_route_stop(i)) : [];
    $("route-result").textContent = reachable ? `${pathLabel(routePath)} · ${engine.web_route_minutes()} min` :
      "No open path between these stops.";
    trace(0, `Route query · ${stops[from]} to ${stops[to]}`);
    drawMap();
  });
  $("demo").addEventListener("click", () => {
    demoStarted = performance.now();
    demoStep = 0;
    $("demo").disabled = true;
    $("stop-demo").hidden = false;
    demoTimer = setInterval(tick, 200);
    tick();
  });
  $("stop-demo").addEventListener("click", () => stopDemo("Pending demo events stopped."));
  $("undo").addEventListener("click", () => {
    stopDemo("Timed demo idle.");
    if (engine.web_undo()) {
      clearQuery();
      render();
      $("trace").replaceChildren(element("p", "Run a route query or close a road to see a new trace.", "empty"));
      log("Previous state restored");
    }
  });
  $("reset").addEventListener("click", reset);
  $("scenario").addEventListener("change", reset);
  new ResizeObserver(drawMap).observe($("map"));
}

function reset() {
  stopDemo("Closes Library → Campus at 5 s and cancels Bus 1 at 12 s.");
  extended = $("scenario").value === "extended";
  engine.web_reset(Number(extended));
  stops = each(engine.web_stop_count(), i => cString(engine.web_stop(i)));
  const choices = stops.map((name, id) => [id, name]);
  const library = stops.indexOf("Library");
  const destination = engine.web_destination();
  for (const id of ["close-form", "cancel-form", "lookup-form", "book-form", "route-form"]) {
    $(id).reset();
  }
  options("from", choices, library);
  options("to", choices, destination);
  options("pickup", choices.filter(([id]) => id !== destination), library);
  $("from").value = String(library);
  $("to").value = String(destination);
  $("pickup").value = String(library);
  $("lookup").placeholder = extended ? "203" : "103";
  $("student-id").placeholder = extended ? "224" : "104";
  options("road", []);
  options("bus", []);
  $("map-view").classList.toggle("expanded", extended);
  $("map-view").scrollLeft = 0;
  $("scenario-summary").textContent = `${engine.web_bus_count()} buses · ${stops.length} stops · ${engine.web_road_count()} roads · ${engine.web_student_count()} student requests`;
  lookupId = bookId = null;
  clearQuery();
  $("lookup-result").textContent = $("book-result").textContent = "";
  $("activity").replaceChildren();
  log("Campus network ready", ["Try a road closure or start the timed demo."]);
  $("trace").replaceChildren(element("p", "Close a road or find a path to inspect heap operations.", "empty"));
  render();
}

async function start() {
  try {
    const response = await fetch("./campus.wasm");
    if (!response.ok) throw new Error(`Engine download returned ${response.status}`);
    const { instance } = await WebAssembly.instantiate(await response.arrayBuffer());
    engine = instance.exports;
    engine._initialize();
    bind();
    $("workspace").hidden = false;
    reset();
    $("loading").hidden = true;
  } catch (error) {
    console.error(error);
    $("loading").textContent = "The simulation engine could not start. Reload the page, or open this showcase through an HTTP server.";
  }
}

start();
