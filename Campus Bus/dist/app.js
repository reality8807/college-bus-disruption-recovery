"use strict";

const $ = id => document.getElementById(id);
const each = (count, read) => Array.from({ length: count }, (_, index) => read(index));
const pathLabel = path => path.map(stop => stops[stop]).join(" → ");
const decoder = new TextDecoder();
const encoder = new TextEncoder();
let engine, stops, roads, buses, students;
let routePath = [];
let lookupId = null, bookId = null;
let hoveredRoad = -1, heapStep = 0;

const quickPoints = [[.13,.25], [.13,.73], [.36,.49], [.59,.23], [.63,.74], [.86,.49]];
const extendedPoints = [
  [.09,.13], [.09,.34], [.09,.59], [.09,.82],
  [.30,.13], [.30,.34], [.30,.59], [.30,.82],
  [.53,.25], [.53,.49], [.73,.71], [.55,.86], [.91,.43]
];
const radialPoints = [
  [.50,.09], [.92,.49], [.50,.91], [.08,.49], [.14,.17], [.86,.82],
  [.50,.24], [.67,.30], [.76,.49], [.67,.69],
  [.50,.76], [.33,.69], [.24,.49], [.33,.30], [.50,.49]
];
const demoPoints = [
  [.10,.49], [.51,.09], [.12,.92], [.90,.49],
  [.31,.49], [.51,.25], [.12,.73], [.74,.49],
  [.27,.77], [.46,.65], [.74,.25], [.54,.49]
];
const networks = {
  quick: {index: 0, points: quickPoints, below: [1, 4, 5], lookupId: 103},
  extended: {index: 1, points: extendedPoints, below: [3, 7, 10, 11, 12], lookupId: 203},
  radial: {index: 2, points: radialPoints, below: [2, 5, 9, 11, 14], sideMarkers: [0, 2], lookupId: 303},
  demo: {index: 3, points: demoPoints, below: [2, 6, 8, 9], sideMarkers: [1, 2], lookupId: 403}
};
let network = networks.demo;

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
    depot: engine.web_bus_depot(i),
    seats: engine.web_bus_load(i), capacity: engine.web_bus_capacity(i),
    minutes: engine.web_bus_minutes(i),
    path: each(engine.web_bus_route_count(i), j => engine.web_bus_route_stop(i, j))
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
    ...buses.map(bus => [String(bus.id), `Bus ${bus.id}`, student => student.bus === bus.id]),
    ["priority", "Priority waiting", student => !student.bus && student.priority],
    ["standard", "Standard waiting", student => !student.bus && !student.priority]
  ].map(([id, title, matches]) => ({ id, title, members: students.filter(matches) }));
  options("rider-group", groups.map(g => [g.id, `${g.title} (${g.members.length})`]), groups[0].id);
  const group = groups.find(g => g.id === $("rider-group").value);
  if (!group.members.length) {
    $("riders").replaceChildren(element("p", "No riders in this group.", "empty"));
  } else {
    const table = element("table", "", "roster-table");
    table.setAttribute("aria-label", group.title);
    const header = table.createTHead().insertRow();
    for (const label of ["Student", "Pickup"]) {
      const cell = element("th", label);
      cell.scope = "col";
      header.append(cell);
    }
    const body = table.createTBody();
    for (const student of group.members) {
      const row = body.insertRow();
      const person = row.insertCell();
      person.append(element("strong", student.name),
        element("small", `#${student.id}${student.priority ? " · Priority" : ""}`));
      const pickup = row.insertCell();
      pickup.textContent = stops[student.pickup];
      if (!student.bus) {
        pickup.append(element("small", student.reason === 1
          ? "No bus serves this pickup" : "Eligible buses are full"));
      }
    }
    $("riders").replaceChildren(table);
  }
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
  $("fleet").replaceChildren(...buses.map(bus => {
    const card = element("article", "", "bus");
    const heading = element("div", "", "bus-head");
    heading.append(element("strong", `Bus ${bus.id}`),
      element("span", ["Ready", "Blocked", "Disabled"][bus.status], bus.status ? "status issue" : "status"));
    card.append(heading, element("small", `${bus.seats}/${bus.capacity} seats`));
    if (!bus.status) card.append(element("p", `${pathLabel(bus.path)} · ${bus.minutes} min`));
    else if (bus.status === 1) card.append(element("p", "A scheduled leg is unreachable."));
    return card;
  }));
  renderRiders();
  renderMapBuses();
  drawMap();
}

function renderMapBuses() {
  const focusedId = document.activeElement?.id;
  $("map-buses").replaceChildren(...buses.map(bus => {
    const disabled = bus.status === 2;
    const action = `${disabled ? "Enable" : "Disable"} Bus ${bus.id}`;
    const marker = element("button", bus.id, "map-bus");
    marker.type = "button";
    marker.id = `map-bus-${bus.id}`;
    marker.classList.toggle("unavailable", bus.status !== 0);
    marker.setAttribute("aria-label", action);
    marker.title = action;
    marker.addEventListener("click", () => incident("bus", bus.id, !disabled));
    return marker;
  }));
  if (focusedId?.startsWith("map-bus-")) $(focusedId)?.focus({ preventScroll: true });
}

function log(title, lines = []) {
  const row = element("li", "");
  row.append(element("strong", title));
  for (const line of lines) row.append(element("div", line));
  $("activity").prepend(row);
  if ($("activity").children.length > 16) $("activity").lastElementChild.remove();
}

function heapTree(nodes, parent, minimum, changed) {
  const list = element("ul", "", parent === -1 ? "heap-roots" : "heap-children");
  for (const node of nodes.filter(n => n.parent === parent)) {
    const branch = element("li", "");
    const card = element("div", "", "heap-node");
    card.classList.toggle("heap-min", node.stop === minimum);
    card.classList.toggle("heap-changed", node.stop === changed);
    card.append(element("strong", stops[node.stop]), element("span", `${node.minutes} min`));
    if (node.stop === minimum) card.append(element("small", "Next minimum"));
    if (node.marked) card.append(element("small", "Marked"));
    branch.append(card);
    if (nodes.some(child => child.parent === node.stop)) {
      branch.append(heapTree(nodes, node.stop, minimum, changed));
    }
    list.append(branch);
  }
  return list;
}

function renderHeapStep() {
  const step = heapStep;
  const count = engine.web_heap_step_count();
  const kind = engine.web_heap_operation(step);
  const stop = engine.web_heap_stop(step);
  const minutes = engine.web_heap_minutes(step);
  const via = engine.web_heap_via(step);
  const source = via < 0 ? "" : ` via ${stops[via]}`;
  const detail = [
    `Add ${stops[stop]} with a tentative time of ${minutes} min${source}.`,
    `Remove ${stops[stop]} at ${minutes} min. Dijkstra has found its shortest time.`,
    `Improve ${stops[stop]} from ${engine.web_heap_previous(step)} to ${minutes} min${source}.`
  ];
  $("heap-action").textContent = ["Insert", "Extract minimum", "Decrease key"][kind];
  $("heap-detail").textContent = detail[kind];
  $("heap-step-label").textContent = `Step ${step + 1} of ${count}`;
  $("heap-slider").value = String(step);
  $("heap-prev").disabled = step === 0;
  $("heap-next").disabled = step === count - 1;

  const nodes = each(engine.web_heap_node_count(step), i => ({
    stop: engine.web_heap_node_stop(step, i), minutes: engine.web_heap_node_minutes(step, i),
    parent: engine.web_heap_node_parent(step, i), marked: Boolean(engine.web_heap_node_marked(step, i))
  }));
  $("heap-forest").replaceChildren(nodes.length
    ? heapTree(nodes, -1, engine.web_heap_minimum(step), stop)
    : element("p", "Heap empty after this operation.", "empty"));
}

function inspectRoute(from, to) {
  const reachable = engine.web_route(from, to);
  const count = engine.web_heap_step_count();
  $("heap-route").textContent = `${stops[from]} → ${stops[to]} · ${reachable ? `${engine.web_route_minutes()} min` : "No open path"}`;
  $("heap-counts").replaceChildren(...[
    ["Inserts", engine.web_inserts()], ["Extractions", engine.web_extracts()],
    ["Key decreases", engine.web_decreases()]
  ].map(([label, value]) => element("span", `${label} · ${value}`)));
  $("heap-slider").max = String(count - 1);
  $("heap-example").hidden = engine.web_decreases() === 0;
  heapStep = 0;
  renderHeapStep();
  return reachable;
}

function clearQuery() {
  routePath = [];
  $("route-result").textContent = "";
}

const roadName = road => `${stops[road.from]} → ${stops[road.to]}`;

function incident(kind, id, disabled) {
  const previousBuses = buses;
  const previousStudents = new Map(students.map(student => [student.id, student]));
  const road = roads[id];
  const result = kind === "road" ? engine.web_set_road_closed(id, Number(disabled)) :
    engine.web_set_bus_disabled(id, Number(disabled));
  const title = kind === "road" ? roadName(road) : `Bus ${id}`;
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
      changes.push(`Bus ${bus.id} is ${["ready again", "blocked", "disabled"][bus.status]}.`);
    } else if (!bus.status && (pathLabel(bus.path) !== pathLabel(before.path) || bus.minutes !== before.minutes)) {
      changes.push(`Bus ${bus.id} route updated · ${before.minutes} → ${bus.minutes} min.`);
    }
  }
  for (const student of students) {
    const before = previousStudents.get(student.id);
    if (student.bus === before.bus && student.reason === before.reason) continue;
    changes.push(student.bus ? `${student.name} rebooked on Bus ${student.bus}.` : describeStudent(student));
  }
  const action = kind === "road" ? `Road ${disabled ? "closed" : "reopened"} · ${title}` :
    `${title} ${disabled ? "disabled" : "enabled"}`;
  log(action, changes);
  $("map-status").textContent = kind === "bus" && !disabled && buses.find(bus => bus.id === id).status === 1
    ? `${title} enabled, but a required road is blocked.` : action;
  if (kind === "road") {
    inspectRoute(road.from, road.to);
  }
}

function toggleRoad(id) {
  const road = roads[id];
  if (!road) return;
  incident("road", id, !road.closed);
}

function mapPoints(canvas) {
  return network.points
    .map(([x, y]) => [canvas.clientWidth * x, canvas.clientHeight * y]);
}

function roadAt(event) {
  const canvas = $("map");
  const rect = canvas.getBoundingClientRect();
  const x = event.clientX - rect.left - canvas.clientLeft;
  const y = event.clientY - rect.top - canvas.clientTop;
  const points = mapPoints(canvas);
  let nearest = -1;
  let distance = event.pointerType === "touch" ? 15 : 10;
  for (const road of roads) {
    const [ax, ay] = points[road.from], [bx, by] = points[road.to];
    const dx = bx - ax, dy = by - ay;
    const length = Math.hypot(dx, dy);
    const along = ((x - ax) * dx + (y - ay) * dy) / length;
    if (along < 12 || along > length - 12) continue;
    const gap = Math.abs((x - ax) * dy - (y - ay) * dx) / length;
    if (gap < distance) {
      distance = gap;
      nearest = road.id;
    }
  }
  return nearest;
}

function hoverRoad(id) {
  if (id === hoveredRoad) return;
  hoveredRoad = id;
  $("map").classList.toggle("road-hover", id >= 0);
  drawMap();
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
  const points = mapPoints(canvas);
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
    if (road.id === hoveredRoad) {
      ctx.strokeStyle = "#f3f8f765";
      ctx.lineWidth = 9;
      ctx.beginPath();
      ctx.moveTo(ax, ay); ctx.lineTo(x, y); ctx.stroke();
    }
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
  points.forEach(([x, y], i) => {
    ctx.beginPath(); ctx.arc(x, y, 8, 0, 2 * Math.PI);
    ctx.fillStyle = i === engine.web_destination() ? "#75f1b7" : "#132631";
    ctx.strokeStyle = "#75f1b7";
    ctx.lineWidth = 2;
    ctx.fill(); ctx.stroke();
    ctx.font = `700 ${width < 370 ? 11 : 14}px system-ui`;
    ctx.fillStyle = "#f3f8f7";
    ctx.textAlign = "center";
    const labelBelow = network.below.includes(i);
    const labelY = y + (labelBelow ? 27 : -17);
    const labelWidth = ctx.measureText(stops[i]).width;
    ctx.fillStyle = "#0c1923";
    ctx.fillRect(x - labelWidth / 2 - 3, labelY - 13, labelWidth + 6, 17);
    ctx.fillStyle = "#f3f8f7";
    ctx.fillText(stops[i], x, labelY);

    const departures = buses.filter(bus => bus.depot === i);
    const verticalDepot = network.sideMarkers?.includes(i);
    const markerY = verticalDepot ? y : y + (labelBelow ? -27 : 27);
    const markerX = verticalDepot ? x + 30 : x;
    departures.forEach((bus, index) => {
      const offset = (index - (departures.length - 1) / 2) * 26;
      const marker = $(`map-bus-${bus.id}`);
      marker.style.left = `${markerX + offset + canvas.clientLeft}px`;
      marker.style.top = `${markerY + canvas.clientTop}px`;
    });
  });
  $("route-legend").hidden = !routePath.length;
}

function bind() {
  const onSubmit = (id, callback) => $(id).addEventListener("submit", event => {
    event.preventDefault();
    callback();
  });
  $("rider-group").addEventListener("change", renderRiders);
  $("map").addEventListener("click", event => toggleRoad(roadAt(event)));
  $("map").addEventListener("pointermove", event => hoverRoad(roadAt(event)));
  $("map").addEventListener("pointerleave", () => hoverRoad(-1));
  $("map-view").addEventListener("keydown", event => {
    if (event.target !== $("map-view")) return;
    switch (event.key) {
      case "ArrowLeft":
      case "ArrowRight": {
        const direction = event.key === "ArrowRight" ? 1 : -1;
        const id = hoveredRoad < 0 ? 0 : (hoveredRoad + direction + roads.length) % roads.length;
        hoverRoad(id);
        const road = roads[id];
        $("map-status").textContent = `${roadName(road)} · ${road.closed ? "Closed" : "Open"}`;
        break;
      }
      case "Enter":
      case " ":
        toggleRoad(Math.max(hoveredRoad, 0));
        break;
      default:
        return;
    }
    event.preventDefault();
  });
  const goToStep = step => {
    heapStep = step;
    renderHeapStep();
  };
  $("heap-prev").addEventListener("click", () => goToStep(heapStep - 1));
  $("heap-next").addEventListener("click", () => goToStep(heapStep + 1));
  $("heap-slider").addEventListener("input", event => goToStep(Number(event.target.value)));
  $("heap-example").addEventListener("click", () => {
    const step = each(engine.web_heap_step_count(), i => engine.web_heap_operation(i)).indexOf(2);
    if (step >= 0) goToStep(step);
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
    const reachable = inspectRoute(from, to);
    routePath = reachable ? each(engine.web_route_count(), i => engine.web_route_stop(i)) : [];
    $("route-result").textContent = reachable ? `${pathLabel(routePath)} · ${engine.web_route_minutes()} min` :
      "No open path between these stops.";
    drawMap();
  });
  $("undo").addEventListener("click", () => {
    if (engine.web_undo()) {
      clearQuery();
      render();
      $("map-status").textContent = "Previous state restored.";
      inspectRoute(Number($("from").value), Number($("to").value));
      log("Previous state restored");
    }
  });
  $("reset").addEventListener("click", reset);
  $("scenario").addEventListener("change", reset);
  new ResizeObserver(drawMap).observe($("map"));
}

function reset() {
  network = networks[$("scenario").value];
  engine.web_reset(network.index);
  stops = each(engine.web_stop_count(), i => cString(engine.web_stop(i)));
  const choices = stops.map((name, id) => [id, name]);
  const library = stops.indexOf("Library");
  const destination = engine.web_destination();
  for (const id of ["lookup-form", "book-form", "route-form"]) {
    $(id).reset();
  }
  options("from", choices, library);
  options("to", choices, destination);
  options("pickup", choices.filter(([id]) => id !== destination), library);
  $("from").value = String(library);
  $("to").value = String(destination);
  $("pickup").value = String(library);
  $("lookup").placeholder = String(network.lookupId);
  $("student-id").placeholder = String(engine.web_student_id(engine.web_student_count() - 1) + 1);
  options("rider-group", []);
  $("map-view").classList.toggle("expanded", network !== networks.quick);
  $("map-view").scrollLeft = 0;
  hoveredRoad = -1;
  $("map").classList.remove("road-hover");
  $("map-status").textContent = "";
  lookupId = bookId = null;
  clearQuery();
  $("lookup-result").textContent = $("book-result").textContent = "";
  $("activity").replaceChildren();
  log("Campus network ready", ["Click a road to try a closure."]);
  inspectRoute(library, destination);
  render();
}

async function start() {
  try {
    const response = await fetch("./campus.wasm?v=10");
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
