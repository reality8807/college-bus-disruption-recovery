"use strict";

const FEED = "https://maps.reclaim.city/bengaluru/rt/";
const areas = {
  majestic: [12.9766, 77.5713],
  yelahanka: [13.1007, 77.5963],
  hebbal: [13.0358, 77.5970],
  peenya: [13.0320, 77.5190],
  indiranagar: [12.9784, 77.6408],
  koramangala: [12.9352, 77.6245],
  whitefield: [12.9698, 77.7500],
  marathahalli: [12.9591, 77.6974],
  krpuram: [13.0075, 77.6959],
  electroniccity: [12.8450, 77.6600],
  banashankari: [12.9250, 77.5640],
  kengeri: [12.9170, 77.4830],
  yeshwanthpur: [13.0285, 77.5400]
};
const $ = id => document.getElementById(id);
function element(tag, text, className) {
  const node = document.createElement(tag);
  node.textContent = text;
  if (className) node.className = className;
  return node;
}
const DEFAULT_MAP_CENTER = [12.9766, 77.5713];
const map = L.map("map", { preferCanvas: true, minZoom: 10, maxZoom: 19 }).setView(DEFAULT_MAP_CENTER, 13);
const mapAttribution = '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap contributors</a>';
const onlineBasemap = L.tileLayer("https://tile.openstreetmap.org/{z}/{x}/{y}.png", {
  maxZoom: 19,
  zIndex: 2,
  referrerPolicy: "strict-origin-when-cross-origin",
  updateWhenIdle: false,
  updateWhenZooming: false,
  keepBuffer: 3
});
map.attributionControl.addAttribution(mapAttribution);

function updateBasemapMode() {
  if ($("basemap-mode").value === "online") onlineBasemap.addTo(map);
  else onlineBasemap.remove();
}

async function loadBundledBasemap() {
  const status = $("basemap-status");
  try {
    const roads = await inflateJsonGzip("basemap-roads.json.gz");
    const places = Array.from($("area").options, option => {
      const [lat, lon] = areas[option.value];
      return { name: option.textContent, lat, lon };
    });
    makeBundledBasemap(roads, places, {
      zIndex: 1, maxZoom: 19, noWrap: true,
      updateWhenIdle: false, updateWhenZooming: false, keepBuffer: 2
    }).addTo(map);
    status.textContent = "";
  } catch (error) {
    status.textContent = "The local street map could not load. You can switch to Detailed online.";
    console.error(error);
  }
}

const stopLayer = L.layerGroup().addTo(map);
const layer = L.layerGroup().addTo(map);
const recoveryLayer = L.layerGroup().addTo(map);
let buses = [];
let trips = new Map();
let routesById = new Map();
let routesByNumber = new Map();
let reportedBusesByRoute = new Map();
let routeCatalogState = "loading";
let routeFeedState = "loading";
const ROUTE_RESULTS_PAGE_SIZE = 12;
let routeResultsLimit = ROUTE_RESULTS_PAGE_SIZE;
let renderedRouteSearch;
const routeNumberOrder = new Intl.Collator(undefined, { numeric: true });
let stopsById = new Map();
let staticStops = [];
let staticTrips = [];
let tripsByService = new Map();
let tripIndicesByStop = new Map();
let stopsGrid = new Map();
let calendarByService = new Map();
let calendarExceptions = new Map();
let liveBusesByTrip = new Map();
let selectedBusId = "";
let selectedRouteShort = "";
const simulatedBreakdowns = new Map();
let markers = new Map();
let requestInFlight = false;
let recoveryChoices = [];
let recoverySearchInProgress = false;
let cEngine = null;
let cStreetReady = false;
let cEnginePromise = null;
let scheduleReady = false;
let schedulePromise = null;
let userMovedMap = false;
const STOP_GRID_DEGREES = 0.01;
// Reference data for the simulated fallback when no practical service is scheduled.
const SCENARIO_NOW_MS = Date.parse("2026-12-07T11:00:00+05:30");
const SCENARIO_DATE_KEY = "20261207";
const SCENARIO_ROUTE = {
  id: "BMTC:764192992cde",
  short: "314 KBS-KFC-D06G",
  long: "Depot-06 Gate Indiranagara ⇔ Kempegowda Bus Station(Majestic/KBS)"
};
const SCENARIO_BUS = {
  id: "SIM-KBS-314",
  simulated: true,
  route: SCENARIO_ROUTE,
  stops: [
    [12.97751,77.57141],[12.97703,77.5858],[12.97386,77.58661],[12.96945,77.58716],
    [12.9682,77.58936],[12.97052,77.5943],[12.96738,77.59946],[12.97036,77.60368],
    [12.97336,77.6099],[12.97315,77.61685],[12.97277,77.62074],[12.97516,77.62544],
    [12.97859,77.62923],[12.97827,77.63218],[12.97843,77.63654],[12.97849,77.63848]
  ],
  nextStopIndex: 1,
  vehicle: {
    vehicle: { label: "SIM-KBS-314" },
    trip: { tripId: "SCENARIO-KBS-314", routeId: SCENARIO_ROUTE.id, directionId: "0" },
    stopId: "station:majestic",
    timestamp: Math.floor(Date.now() / 1000),
    position: { latitude: 12.9781448, longitude: 77.5722996, bearing: 90 }
  }
};
function createSimulationBus(id, stops) {
  const route = { id: `SIM-ROUTE-${id}`, short: id, long: `Simulated service ${id}` };
  return {
    id, simulated: true, route, stops, nextStopIndex: 1,
    vehicle: {
      vehicle: { label: id }, trip: { tripId: `SCENARIO-${id}`, routeId: route.id, directionId: "0" },
      stopId: "", timestamp: Math.floor(Date.now() / 1000),
      position: { latitude: stops[0][0], longitude: stops[0][1], bearing: 0 }
    }
  };
}
const simBuses = [
  SCENARIO_BUS,
  createSimulationBus("SIM-1", [[12.982,77.56],[12.9766,77.5713],[12.984,77.59]]),
  createSimulationBus("SIM-2", [[12.968,77.56],[12.9766,77.5713],[12.986,77.60]]),
  createSimulationBus("SIM-3", [[12.989,77.57],[12.9766,77.5713],[12.958,77.59]])
];
const walkingRouteCache = new Map();

function findBusById(id) {
  return simBuses.find(bus => bus.id === id) || buses.find(bus => bus.id === id) || null;
}


function ageLabel(timestamp) {
  const seconds = Math.max(0, Math.floor(Date.now() / 1000 - timestamp));
  if (seconds < 60) return `${seconds}s ago`;
  if (seconds < 3600) return `${Math.floor(seconds / 60)}m ago`;
  return `${Math.floor(seconds / 3600)}h ago`;
}

function positionFor(bus) {
  const position = bus.vehicle?.position || {};
  const breakdown = simulatedBreakdowns.get(bus.id);
  return breakdown ? { ...position, latitude: breakdown.latitude, longitude: breakdown.longitude } : position;
}

function stopName(stopId) {
  if (stopId == null || stopId === "") return "Stop name unavailable";
  return stopsById.get(String(stopId)) || "Stop name unavailable";
}

function stopLabel(stop) {
  const parent = stop.parent >= 0 ? staticStops[stop.parent] : null;
  return parent && parent.name !== stop.name ? `${stop.name} — ${parent.name}` : stop.name;
}

function closestStaticStop(lat, lon) {
  if (!staticStops.length) return null;
  let best = null, bestDistance = Infinity;
  const cx = Math.floor(lon / STOP_GRID_DEGREES), cy = Math.floor(lat / STOP_GRID_DEGREES);
  for (let radius = 0; radius <= 2; radius++) {
    for (let y = cy - radius; y <= cy + radius; y++) for (let x = cx - radius; x <= cx + radius; x++) {
      if (radius && Math.abs(x - cx) < radius && Math.abs(y - cy) < radius) continue;
      for (const index of stopsGrid.get(`${x}:${y}`) || []) {
        const stop = staticStops[index];
        const distance = map.distance([lat, lon], [stop.lat, stop.lon]);
        if (distance < bestDistance) { best = stop; bestDistance = distance; }
      }
    }
    if (best) break;
  }
  return best;
}

function buildStopIndexes() {
  stopsById = new Map(staticStops.map((stop, index) => [stop.id, stop.name]));
  const stopIndexById = new Map(staticStops.map((stop, index) => [stop.id, index]));
  stopsGrid = new Map();
  staticStops.forEach((stop, index) => {
    stop.parent = stop.parentId ? (stopIndexById.get(stop.parentId) ?? -1) : -1;
    const key = `${Math.floor(stop.lon / STOP_GRID_DEGREES)}:${Math.floor(stop.lat / STOP_GRID_DEGREES)}`;
    if (!stopsGrid.has(key)) stopsGrid.set(key, []);
    stopsGrid.get(key).push(index);
  });
}

function stopsInBounds(bounds) {
  const south = bounds.getSouth(), north = bounds.getNorth();
  const west = bounds.getWest(), east = bounds.getEast();
  const minX = Math.floor(west / STOP_GRID_DEGREES), maxX = Math.floor(east / STOP_GRID_DEGREES);
  const minY = Math.floor(south / STOP_GRID_DEGREES), maxY = Math.floor(north / STOP_GRID_DEGREES);
  const cellCount = (maxX - minX + 1) * (maxY - minY + 1);
  if (cellCount > 12000) {
    return staticStops.filter(stop => bounds.contains([stop.lat, stop.lon]));
  }
  const visible = [];
  for (let y = minY; y <= maxY; y++) for (let x = minX; x <= maxX; x++) {
    for (const index of stopsGrid.get(`${x}:${y}`) || []) {
      const stop = staticStops[index];
      if (bounds.contains([stop.lat, stop.lon])) visible.push(stop);
    }
  }
  return visible;
}

function requestUserLocation() {
  if (!navigator.geolocation) return;
  navigator.geolocation.getCurrentPosition(({ coords }) => {
    if (userMovedMap) return;
    map.setView([coords.latitude, coords.longitude], 14, { animate: true });
  }, undefined, { enableHighAccuracy: false, timeout: 8000, maximumAge: 120000 });
}

async function openGzip(url) {
  const response = await fetch(url, { cache: "no-cache" });
  if (!response.ok) throw new Error(`${url} request failed (${response.status})`);
  if (!window.DecompressionStream) throw new Error("A current browser with gzip decompression support is required.");
  return new Response(response.body.pipeThrough(new DecompressionStream("gzip")));
}

async function inflateJsonGzip(url) {
  return (await openGzip(url)).json();
}

function copyIntsIntoWasm(values) {
  const data = values instanceof Int32Array ? values : Int32Array.from(values);
  const pointer = cEngine.bmtc_alloc(data.byteLength);
  if (!pointer) throw new Error("C engine could not allocate its input buffer.");
  new Int32Array(cEngine.memory.buffer, pointer, data.length).set(data);
  return pointer;
}

async function loadCRecoveryEngine() {
  const wasm = fetch("bmtc-engine.wasm", { cache: "no-cache" }).then(async wasmResponse => {
    if (!wasmResponse.ok) throw new Error(`C recovery engine failed to load (${wasmResponse.status})`);
    return WebAssembly.instantiate(await wasmResponse.arrayBuffer());
  });
  const packedRoads = openGzip("street-network.bin.gz").then(response => response.arrayBuffer());
  const [{ instance }, packed] = await Promise.all([wasm, packedRoads]);
  cEngine = instance.exports;
  if (!cEngine.memory || !cEngine.bmtc_web_query) throw new Error("C recovery engine exports are incomplete.");
  if (cEngine._initialize) cEngine._initialize();
  if (packed.byteLength < 12) throw new Error("Incomplete street graph.");
  const header = new DataView(packed);
  const nodeCount = header.getUint32(4, true), edgeCount = header.getUint32(8, true);
  if (header.getUint32(0) !== 0x42524731 || packed.byteLength !== 12 + nodeCount * 8 + edgeCount * 20) {
    throw new Error("Invalid packed street graph.");
  }
  const nodes = new Int32Array(packed, 12, nodeCount * 2);
  const edges = new Int32Array(packed, 12 + nodeCount * 8, edgeCount * 5);
  const nodePointer = copyIntsIntoWasm(nodes), edgePointer = copyIntsIntoWasm(edges);
  if (!cEngine.bmtc_web_load_roads(nodes.length / 2, nodePointer, edges.length / 5, edgePointer)) throw new Error("C engine rejected the OSM street graph.");
  cEngine.bmtc_free(nodePointer); cEngine.bmtc_free(edgePointer);
  const stopCoords = new Int32Array(staticStops.length * 2);
  staticStops.forEach((stop, i) => { stopCoords[i * 2] = Math.round(stop.lat * 1e6); stopCoords[i * 2 + 1] = Math.round(stop.lon * 1e6); });
  const stopPointer = copyIntsIntoWasm(stopCoords);
  if (!cEngine.bmtc_web_load_stops(staticStops.length, stopPointer)) throw new Error("C engine could not index BMTC stop locations.");
  cEngine.bmtc_free(stopPointer);
  cStreetReady = true;
}

function ensureCRecoveryEngine() {
  if (cStreetReady) return Promise.resolve();
  if (!cEnginePromise) {
    cEnginePromise = loadCRecoveryEngine().catch(error => {
      cEnginePromise = null;
      throw error;
    });
  }
  return cEnginePromise;
}

async function loadTransitSchedule() {
  const index = await inflateJsonGzip("transit-index.json.gz");
  staticTrips = index.trips;
  tripsByService = new Map();
  tripIndicesByStop = new Map();
  for (let tripIndex = 0; tripIndex < staticTrips.length; tripIndex++) {
    const serviceId = staticTrips[tripIndex][2];
    if (!tripsByService.has(serviceId)) tripsByService.set(serviceId, []);
    tripsByService.get(serviceId).push(tripIndex);
    for (const stopIndex of staticTrips[tripIndex][5]) {
      const root = rootStopIndex(stopIndex);
      if (!tripIndicesByStop.has(root)) tripIndicesByStop.set(root, []);
      tripIndicesByStop.get(root).push(tripIndex);
    }
  }
  calendarByService = new Map(index.calendar.map(row => [row[0], row]));
  calendarExceptions = new Map(index.exceptions.map(row => [`${row[0]}:${row[1]}`, Number(row[2])]));
  scheduleReady = true;
}

function ensureTransitSchedule() {
  if (scheduleReady) return Promise.resolve();
  if (!schedulePromise) {
    schedulePromise = loadTransitSchedule().catch(error => {
      schedulePromise = null;
      throw error;
    });
  }
  return schedulePromise;
}

function renderStopLayer() {
  if (!staticStops.length) return;
  stopLayer.clearLayers();
  if (!$('show-stops').checked) {
    $('stop-layer-count').textContent = 'Bus-stop markers hidden';
    return;
  }
  const bounds = map.getBounds();
  const visible = stopsInBounds(bounds);
  const zoom = map.getZoom();
  if (zoom < 14 || visible.length > 500) {
    const clusters = new Map();
    for (const stop of visible) {
      const point = map.latLngToLayerPoint([stop.lat, stop.lon]);
      const key = `${Math.floor(point.x / 48)}:${Math.floor(point.y / 48)}`;
      if (!clusters.has(key)) clusters.set(key, { x: 0, y: 0, count: 0 });
      const cluster = clusters.get(key);
      cluster.x += stop.lat; cluster.y += stop.lon; cluster.count++;
    }
    for (const cluster of clusters.values()) {
      const position = [cluster.x / cluster.count, cluster.y / cluster.count];
      const marker = L.marker(position, { icon: L.divIcon({ className: '', html: `<span class="bus-stop-cluster">${cluster.count}</span>`, iconSize: [31, 31], iconAnchor: [15, 15] }) });
      marker.bindPopup(`${cluster.count} BMTC bus stops in this area. Zoom in to see each stop.`).addTo(stopLayer);
    }
    $('stop-layer-count').textContent = `${visible.length.toLocaleString()} stops in view · grouped; zoom in to inspect`;
    return;
  }
  for (const stop of visible) {
    const marker = L.circleMarker([stop.lat, stop.lon], {
      radius: zoom >= 15 ? 6 : 5,
      color: '#07131b', weight: 2, opacity: 1,
      fillColor: '#ffc928', fillOpacity: 1,
      className: 'bus-stop-marker'
    });
    marker.bindTooltip(stopLabel(stop), { direction: 'top', offset: [0, -5], className: 'stop-tooltip' });
    const popupContent = document.createElement('div');
    const title = element('strong', 'BMTC bus stop');
    const name = element('div', stopLabel(stop));
    popupContent.append(title, name);
    marker.bindPopup(popupContent).addTo(stopLayer);
  }
  $('stop-layer-count').textContent = `${visible.length.toLocaleString()} BMTC bus stops in view · hover or tap a marker`;
}

function kolkataDateParts(epoch = Date.now()) {
  const parts = new Intl.DateTimeFormat("en-GB", {
    timeZone: "Asia/Kolkata", year: "numeric", month: "2-digit", day: "2-digit",
    weekday: "short", hour: "2-digit", minute: "2-digit", second: "2-digit", hourCycle: "h23"
  }).formatToParts(epoch);
  return Object.fromEntries(parts.map(part => [part.type, part.value]));
}

function serviceDateKey(date) { return `${date.getUTCFullYear()}${String(date.getUTCMonth() + 1).padStart(2, "0")}${String(date.getUTCDate()).padStart(2, "0")}`; }

function activeServiceContexts(now = Date.now()) {
  const current = kolkataDateParts(now);
  const baseDate = new Date(Date.UTC(Number(current.year), Number(current.month) - 1, Number(current.day)));
  const weekdayNumber = { Mon: 0, Tue: 1, Wed: 2, Thu: 3, Fri: 4, Sat: 5, Sun: 6 };
  const currentSeconds = Number(current.hour) * 3600 + Number(current.minute) * 60 + Number(current.second);
  const dates = [0, 1];
  if (currentSeconds < 5 * 3600) dates.unshift(-1);
  const contexts = [];
  for (const dayOffset of dates) {
    const date = new Date(baseDate.getTime() + dayOffset * 86400000);
    const dateKey = serviceDateKey(date);
    const weekday = (date.getUTCDay() + 6) % 7;
    const midnight = Date.UTC(date.getUTCFullYear(), date.getUTCMonth(), date.getUTCDate()) - 330 * 60000;
    for (const [serviceId, calendar] of calendarByService) {
      const runsByCalendar = dateKey >= calendar[1] && dateKey <= calendar[2] && Number(calendar[3 + weekday]) === 1;
      const exception = calendarExceptions.get(`${serviceId}:${dateKey}`);
      const runs = exception === 1 || (exception !== 2 && runsByCalendar);
      if (runs) contexts.push({ dateKey, midnight, serviceId });
    }
    for (const [key, exception] of calendarExceptions) {
      const [serviceId, exceptionDate] = key.split(":");
      if (exceptionDate === dateKey && exception === 1 && !contexts.some(item => item.dateKey === dateKey && item.serviceId === serviceId)) {
        contexts.push({ dateKey, midnight, serviceId });
      }
    }
  }
  return contexts;
}

function scheduledEvent(context, seconds) {
  return seconds < 0 ? NaN : context.midnight + seconds * 1000;
}

function liveEventTime(update, stopSequence, stopId, kind) {
  const entry = (update?.stopTimeUpdate || []).find(item =>
    (item.stopSequence != null && Number(item.stopSequence) === stopSequence) ||
    (item.stopSequence == null && String(item.stopId) === String(stopId))
  );
  const event = entry?.[kind] || entry?.arrival || entry?.departure;
  const time = Number(event?.time || 0) * 1000;
  return time > 0 ? time : NaN;
}

function liveBusForTrip(trip) {
  const bus = liveBusesByTrip.get(trip[0]);
  if (!bus || simulatedBreakdowns.has(bus.id)) return null;
  const timestamp = Number(bus.vehicle.timestamp || 0);
  return Date.now() / 1000 - timestamp <= 180 ? bus : null;
}

function destinationStopIndex() {
  const query = $("destination-stop").value.trim().toLocaleLowerCase();
  if (!query) return -1;
  return staticStops.findIndex(stop => stopLabel(stop).toLocaleLowerCase() === query || stop.name.toLocaleLowerCase() === query);
}

function suggestDestinationStops() {
  const input = $("destination-stop");
  const query = input.value.trim().toLocaleLowerCase();
  const list = $("destination-options");
  if (query.length < 2) { list.replaceChildren(); return; }
  const matches = staticStops.filter(stop => stopLabel(stop).toLocaleLowerCase().includes(query)).slice(0, 30);
  list.replaceChildren(...matches.map(stop => {
    const option = document.createElement("option"); option.value = stopLabel(stop); return option;
  }));
}

function rootStopIndex(index) {
  const parent = staticStops[index]?.parent ?? -1;
  return parent >= 0 ? parent : index;
}

function scenarioTripFilter(destinationIndex, breakdown, contexts) {
  if (!contexts.length) return new Set();
  const activeServices = new Set(contexts.map(context => context.serviceId));
  const destinationRoot = rootStopIndex(destinationIndex);
  const destinationTrips = new Set((tripIndicesByStop.get(destinationRoot) || [])
    .filter(index => activeServices.has(staticTrips[index][2])));
  const transferRoots = new Set();
  for (const tripIndex of destinationTrips) {
    const sequence = staticTrips[tripIndex][5];
    const destinationPosition = sequence.findIndex(stopIndex => rootStopIndex(stopIndex) === destinationRoot);
    for (let i = 0; i < destinationPosition; i++) transferRoots.add(rootStopIndex(sequence[i]));
  }

  const originRoots = new Set();
  for (let stopIndex = 0; stopIndex < staticStops.length; stopIndex++) {
    const stop = staticStops[stopIndex];
    const dx = (stop.lon - breakdown.longitude) * 108000;
    const dy = (stop.lat - breakdown.latitude) * 111000;
    if (dx * dx + dy * dy <= 2500 * 2500) originRoots.add(rootStopIndex(stopIndex));
  }
  const originTrips = new Set();
  for (const root of originRoots) for (const tripIndex of tripIndicesByStop.get(root) || []) originTrips.add(tripIndex);
  const relevantTrips = new Set(destinationTrips);
  for (const tripIndex of originTrips) {
    if (!activeServices.has(staticTrips[tripIndex][2])) continue;
    let boardedNearOrigin = false;
    for (const stopIndex of staticTrips[tripIndex][5]) {
      const root = rootStopIndex(stopIndex);
      if (originRoots.has(root)) boardedNearOrigin = true;
      else if (boardedNearOrigin && transferRoots.has(root)) {
        relevantTrips.add(tripIndex);
        break;
      }
    }
  }
  return relevantTrips;
}

function buildEngineConnections(nowMs, { ignoreLiveFeed = false, allowedTrips = null,
  contexts = activeServiceContexts(nowMs), horizonHours = 18 } = {}) {
  const now = Math.floor(nowMs / 1000), maxTime = now + horizonHours * 3600;
  const rows = [];
  let tripRunCount = 0;
  for (const context of contexts) {
    const serviceTrips = tripsByService.get(context.serviceId) || [];
    for (const tripIndex of serviceTrips) {
      if (allowedTrips && !allowedTrips.has(tripIndex)) continue;
      const trip = staticTrips[tripIndex];
      if (trip[2] !== context.serviceId) continue;
      const liveBus = ignoreLiveFeed ? null : liveBusesByTrip.get(trip[0]);
      if (liveBus && simulatedBreakdowns.has(liveBus.id)) continue;
      const update = liveBus && Date.now() / 1000 - Number(liveBus.vehicle.timestamp || 0) <= 180 ? trips.get(trip[0]) : null;
      if (!update && allowedTrips) {
        const first = Math.max(trip[7][0], trip[8][0]);
        const last = Math.max(trip[7].at(-1), trip[8].at(-1));
        if (first >= 0 && scheduledEvent(context, first) / 1000 > maxTime) continue;
        if (last >= 0 && scheduledEvent(context, last) / 1000 < now) continue;
      }
      const runId = tripRunCount;
      for (let sequence = 0; sequence + 1 < trip[5].length; sequence++) {
        const from = rootStopIndex(trip[5][sequence]), to = rootStopIndex(trip[5][sequence + 1]);
        if (from === to) continue;
        const fromIndex = trip[5][sequence], toIndex = trip[5][sequence + 1];
        const scheduledDeparture = scheduledEvent(context, Number(trip[8][sequence] >= 0 ? trip[8][sequence] : trip[7][sequence]));
        const scheduledArrival = scheduledEvent(context, Number(trip[7][sequence + 1] >= 0 ? trip[7][sequence + 1] : trip[8][sequence + 1]));
        const realtimeDeparture = update ? liveEventTime(update, Number(trip[6][sequence]), staticStops[fromIndex].id, "departure") : NaN;
        const realtimeArrival = update ? liveEventTime(update, Number(trip[6][sequence + 1]), staticStops[toIndex].id, "arrival") : NaN;
        const departure = Math.floor((Number.isFinite(realtimeDeparture) && realtimeDeparture > nowMs ? realtimeDeparture : scheduledDeparture) / 1000);
        const arrival = Math.floor((Number.isFinite(realtimeArrival) && realtimeArrival > 0 ? realtimeArrival : scheduledArrival) / 1000);
        if (!Number.isFinite(departure) || !Number.isFinite(arrival) || departure < now || departure > maxTime || arrival < departure || arrival > maxTime) continue;
        if (tripRunCount === runId) tripRunCount++;
        rows.push(from, to, departure, arrival, runId, tripIndex, 0, sequence);
      }
    }
  }
  return { connections: Int32Array.from(rows), tripRunCount };
}

function readEngineChoice(index, destinationIndex, nowSeconds, ignoreLiveFeed = false) {
  const get = (field, leg = 0) => cEngine.bmtc_web_option_field(index, field, leg);
  const kind = get(0), arrival = get(1), walkMeters = get(2), walkSeconds = get(3), legCount = get(4);
  if (kind === 0) return {
    mode: "walk", destinationIndex: rootStopIndex(destinationIndex), arrival, walkMeters,
    firstWalkMinutes: Math.ceil(walkSeconds / 60), totalMinutes: Math.max(1, Math.ceil((arrival - nowSeconds) / 60))
  };
  const ride = leg => {
    const tripIndex = get(5, leg), trip = staticTrips[tripIndex];
    if (!trip) return null;
    const boardIndex = get(7, leg), alightIndex = get(8, leg), departure = get(9, leg), legArrival = get(10, leg);
    const liveBus = ignoreLiveFeed ? null : liveBusForTrip(trip);
    return { trip, liveBus, boardIndex, alightIndex, boardTime: departure * 1000, arrival: legArrival * 1000 };
  };
  const first = ride(0), second = legCount > 1 ? ride(1) : null;
  if (!first) return null;
  const firstStop = staticStops[first.boardIndex], transferStop = second ? staticStops[first.alightIndex] : null;
  const secondBoardStop = second ? staticStops[second.boardIndex] : null;
  const firstWalkMinutes = Math.ceil(walkSeconds / 60);
  return {
    mode: "bus", first, second, firstStop, transferStop, secondBoardStop, arrival,
    walkMeters, firstWalkMinutes,
    firstWaitMinutes: Math.max(0, Math.ceil((first.boardTime / 1000 - nowSeconds - walkSeconds) / 60)),
    firstRideMinutes: Math.max(1, Math.ceil((first.arrival - first.boardTime) / 60000)),
    transferWalkMeters: 0, transferWalkMinutes: 0,
    transferWaitMinutes: second ? Math.max(0, Math.ceil((second.boardTime - first.arrival) / 60000)) : 0,
    secondRideMinutes: second ? Math.max(1, Math.ceil((second.arrival - second.boardTime) / 60000)) : 0,
    totalMinutes: Math.max(1, Math.ceil((arrival - nowSeconds) / 60))
  };
}

function keepPracticalRecoveryChoices(choices) {
  const walk = choices.find(choice => choice.mode === "walk");
  const absoluteLimitMinutes = 4 * 60;
  const practicalLimitMinutes = walk
    ? Math.min(absoluteLimitMinutes, Math.max(walk.totalMinutes + 15, Math.ceil(walk.totalMinutes * 1.5)))
    : absoluteLimitMinutes;
  return choices.filter(choice => choice.mode === "walk" || choice.totalMinutes <= practicalLimitMinutes);
}

function queryRecovery(breakdown, destinationIndex, nowMs, options) {
  const nowSeconds = Math.floor(nowMs / 1000);
  const { connections, tripRunCount } = buildEngineConnections(nowMs, options);
  const pointer = connections.length ? copyIntsIntoWasm(connections) : 0;
  try {
    cEngine.bmtc_web_query(breakdown.latitude, breakdown.longitude, rootStopIndex(destinationIndex),
      nowSeconds, pointer, connections.length / 8, tripRunCount);
    return keepPracticalRecoveryChoices(
      Array.from({ length: cEngine.bmtc_web_option_count() }, (_, index) =>
        readEngineChoice(index, destinationIndex, nowSeconds, options.ignoreLiveFeed))
        .filter(Boolean)
    ).sort((a, b) => a.totalMinutes - b.totalMinutes);
  } finally {
    if (pointer) cEngine.bmtc_free(pointer);
  }
}

async function findJourneyOptions() {
  if (recoverySearchInProgress) return;
  const busId = selectedBusId;
  const breakdown = simulatedBreakdowns.get(busId);
  const scenarioMode = busId === SCENARIO_BUS.id;
  const destinationIndex = destinationStopIndex();
  if (!breakdown) {
    $("recovery-results").replaceChildren(element("p", "Simulate a breakdown under Find buses to start.", "recovery-empty"));
    return;
  }
  if (destinationIndex < 0) {
    $("destination-help").textContent = "Choose a stop from the suggestions.";
    $("destination-help").hidden = false;
    return;
  }
  $("destination-help").hidden = true;
  const nowMs = Date.now();
  const findButton = $("find-recovery");
  recoverySearchInProgress = true;
  findButton.disabled = true;
  findButton.textContent = "Loading routes…";
  $("recovery-results").replaceChildren(element("p", "Loading routes…", "muted"));
  try {
    await Promise.all([ensureCRecoveryEngine(), ensureTransitSchedule()]);
    findButton.textContent = "Searching routes…";
    await new Promise(resolve => requestAnimationFrame(resolve));
    if (selectedBusId !== busId || simulatedBreakdowns.get(busId) !== breakdown ||
      destinationStopIndex() !== destinationIndex) return;
    const destination = staticStops[destinationIndex];
    const contexts = activeServiceContexts(nowMs);
    recoveryChoices = queryRecovery(breakdown, destinationIndex, nowMs, scenarioMode ? {
      contexts, ignoreLiveFeed: true, horizonHours: 4,
      allowedTrips: scenarioTripFilter(destinationIndex, breakdown, contexts)
    } : { contexts });
    if (scenarioMode && destination.name === "Indiranagara Metro Station" &&
      !recoveryChoices.some(choice => choice.mode === "bus")) {
      // Reuse a known service window as a labelled simulation, anchored to this search.
      const reference = activeServiceContexts(SCENARIO_NOW_MS)
        .filter(context => context.dateKey === SCENARIO_DATE_KEY)
        .map(context => ({ ...context, midnight: context.midnight + nowMs - SCENARIO_NOW_MS }));
      const sample = queryRecovery(breakdown, destinationIndex, nowMs, {
        contexts: reference, ignoreLiveFeed: true, horizonHours: 4,
        allowedTrips: scenarioTripFilter(destinationIndex, breakdown, reference)
      });
      if (sample.some(choice => choice.mode === "bus")) {
        recoveryChoices = sample.map(choice => ({ ...choice, simulatedSchedule: choice.mode === "bus" }));
      }
    }
    renderRecoveryResults(destination);
  } catch (error) {
    $("recovery-results").replaceChildren(element("p", "Couldn’t load routes. Try again.", "recovery-empty"));
    console.error("Route search failed", error);
  } finally {
    recoverySearchInProgress = false;
    findButton.textContent = "Find bus options";
    findButton.disabled = !simulatedBreakdowns.has(selectedBusId);
  }
}

function minutesText(minutes) {
  const hours = Math.floor(minutes / 60), remainder = minutes % 60;
  return hours ? `${hours} hr ${remainder} min` : `${minutes} min`;
}

function busDescription(ride, simulatedSchedule = false) {
  const route = ride.trip[1], routeInfo = routesById.get(route);
  const short = routeInfo?.short || route;
  const endpoints = routeEndpoints(routeInfo);
  const direction = ride.trip[4] ? ` toward ${ride.trip[4]}` : endpoints && ride.trip[3] !== ""
    ? ` (${Number(ride.trip[3]) === 0 ? `${endpoints[0]} → ${endpoints[1]}` : `${endpoints[1]} → ${endpoints[0]}`})` : "";
  const vehicle = simulatedSchedule ? " (simulated)" :
    ride.liveBus ? ` (live bus ${busLabel(ride.liveBus)})` : " (scheduled)";
  return `Route ${short}${direction}${vehicle}`;
}

function bengaluruTime(seconds) {
  return new Date(seconds * 1000).toLocaleTimeString("en-IN", {
    timeZone: "Asia/Kolkata", hour: "numeric", minute: "2-digit"
  });
}

function renderRecoveryResults(destination) {
  const container = $("recovery-results");
  container.replaceChildren();
  if (!recoveryChoices.length) {
    container.append(element("p", "No journey found. Try a different destination.", "recovery-empty"));
    return;
  }
  container.append(element("h3", "Recommended", "recovery-heading"));
  for (const [index, choice] of recoveryChoices.entries()) {
    const recommended = index === 0;
    if (index === 1) container.append(element("h3", "Other options", "recovery-heading"));
    const card = element(recommended ? "article" : "details", "", `recovery-card${recommended ? " best" : ""}`);
    const mode = choice.mode === "walk" ? "Walk all the way" : choice.second ? "Bus with one transfer" : "Direct bus";
    const simulation = choice.simulatedSchedule ? " · simulated" : "";
    const title = element(recommended ? "h4" : "summary", `${minutesText(choice.totalMinutes)} · ${mode}${simulation}`, "recovery-title");
    const eta = element("p", `Estimated arrival ${bengaluruTime(choice.arrival)} IST`, "eta");
    const legs = document.createElement("ol"); legs.className = "recovery-legs";
    if (choice.mode === "walk") {
      legs.append(element("li", `Walk ${choice.walkMeters.toLocaleString()} m to ${stopLabel(destination)}.`));
    } else {
      const wait = choice.firstWaitMinutes ? `Wait about ${choice.firstWaitMinutes} min, then board` : "Board";
      legs.append(
        element("li", `Walk to ${stopLabel(choice.firstStop)} · ${choice.walkMeters.toLocaleString()} m, about ${choice.firstWalkMinutes} min.`),
        element("li", `${wait} ${busDescription(choice.first, choice.simulatedSchedule)}.`)
      );
      if (choice.second) {
        const exit = stopLabel(choice.transferStop), board = stopLabel(choice.secondBoardStop);
        const transferWait = choice.transferWaitMinutes ? ` Wait about ${choice.transferWaitMinutes} min.` : "";
        legs.append(element("li", `Transfer at ${exit}.${transferWait} Board ${busDescription(choice.second, choice.simulatedSchedule)}${exit !== board ? ` at ${board}` : ""}.`));
      }
      legs.append(element("li", `Get off at ${stopLabel(destination)}.`));
    }
    const mapButton = element("button", "Show route on map", "show-journey"); mapButton.type = "button";
    mapButton.addEventListener("click", () => showJourneyOnMap(choice, destination, card));
    card.append(title, eta, legs, mapButton);
    container.append(card);
  }
}

function journeyMarker(point, title, description, className, label) {
  const iconSize = className === "destination" ? [34, 42] : [34, 34];
  const anchor = className === "destination" ? [17, 40] : [17, 17];
  const icon = L.divIcon({
    className: "journey-marker-shell",
    html: `<span class="journey-marker ${className}" aria-hidden="true"></span>`,
    iconSize, iconAnchor: anchor
  });
  const popup = document.createElement("div");
  popup.append(element("strong", title), element("div", description));
  L.marker(point, { icon, zIndexOffset: 1200 })
    .bindPopup(popup)
    .bindTooltip(label, { permanent: true, direction: className === "destination" ? "right" : "top", offset: className === "destination" ? [12, -20] : [0, -15], className: `journey-tooltip ${className}` })
    .addTo(recoveryLayer);
}

function journeyLegend(choice) {
  $("bus-journey-key").hidden = choice.mode !== "bus";
  $("journey-legend").hidden = false;
}

function transitSegment(ride, startStop, endStop) {
  const sequence = ride.trip[5];
  const root = index => rootStopIndex(index);
  const starts = [];
  for (let i = 0; i < sequence.length; i++) if (root(sequence[i]) === ride.boardIndex) starts.push(i);
  let first = -1, last = -1;
  for (const start of starts) {
    for (let i = start + 1; i < sequence.length; i++) {
      if (root(sequence[i]) === ride.alightIndex) { first = start; last = i; break; }
    }
    if (first >= 0) break;
  }
  const points = [startStop.lat == null ? startStop : [startStop.lat, startStop.lon]];
  if (first >= 0) {
    for (let i = first; i <= last; i++) {
      const stop = staticStops[sequence[i]];
      if (stop) points.push([stop.lat, stop.lon]);
    }
  }
  points.push(endStop.lat == null ? endStop : [endStop.lat, endStop.lon]);
  return points;
}

function showJourneyOnMap(choice, destination, card) {
  recoveryLayer.clearLayers();
  $("journey-legend").hidden = true;
  const breakdown = simulatedBreakdowns.get(selectedBusId);
  if (!breakdown) return;
  const start = [breakdown.latitude, breakdown.longitude];
  const pathStop = choice.mode === "walk" ? choice.destinationIndex : choice.first.boardIndex;
  if (!cEngine.bmtc_web_walk_route_to_stop(pathStop)) {
    card.append(element("p", "No pedestrian path is available in the loaded street graph for this location.", "walk-router-note error"));
    return;
  }
  const path = [];
  for (let i = 0; i < cEngine.bmtc_web_walk_path_count(); i++) {
    const node = cEngine.bmtc_web_walk_path_node(i);
    path.push([cEngine.bmtc_web_road_lat(node) / 1e6, cEngine.bmtc_web_road_lon(node) / 1e6]);
  }
  const stopPoints = [start, ...path];
  const drawWalk = endpoint => {
    const coordinates = [start, ...path, endpoint];
    L.polyline(coordinates, { color: "#e38b17", weight: 6, opacity: .96, lineCap: "round", lineJoin: "round" }).addTo(recoveryLayer);
    stopPoints.push(endpoint);
  };
  journeyLegend(choice);
  if (choice.mode === "walk") {
    const end = [destination.lat, destination.lon];
    drawWalk(end);
    journeyMarker(start, "Breakdown location", "Start of the walking-only route.", "breakdown", "Breakdown");
    journeyMarker(end, "Destination bus stop", stopLabel(destination), "destination", `Destination · ${stopLabel(destination)}`);
  } else {
    const board = [choice.firstStop.lat, choice.firstStop.lon];
    drawWalk(board);
    journeyMarker(start, "Breakdown location", "Walk along the orange pedestrian route.", "breakdown", "Breakdown");
    journeyMarker(board, "Board bus", stopLabel(choice.firstStop), "boarding", `Board · ${stopLabel(choice.firstStop)}`);
    if (choice.second) {
      const transfer = [choice.transferStop.lat, choice.transferStop.lon];
      const secondBoard = [choice.secondBoardStop.lat, choice.secondBoardStop.lon];
      journeyMarker(transfer, "Transfer stop", stopLabel(choice.transferStop), "transfer", `Transfer · ${stopLabel(choice.transferStop)}`);
      journeyMarker(secondBoard, "Board second bus", stopLabel(choice.secondBoardStop), "boarding", `Board · ${stopLabel(choice.secondBoardStop)}`);
      const secondPath = transitSegment(choice.second, choice.secondBoardStop, destination);
      L.polyline(secondPath, { color: "#2778ef", weight: 6, opacity: .96, lineCap: "round", lineJoin: "round" }).addTo(recoveryLayer);
      stopPoints.push(...secondPath);
    }
    const end = [destination.lat, destination.lon];
    const firstPath = transitSegment(choice.first, choice.firstStop, choice.second ? choice.transferStop : destination);
    L.polyline(firstPath, { color: "#2778ef", weight: 6, opacity: .96, lineCap: "round", lineJoin: "round" }).addTo(recoveryLayer);
    stopPoints.push(...firstPath, end);
    journeyMarker(end, "Destination bus stop", stopLabel(destination), "destination", `Destination · ${stopLabel(destination)}`);
  }
  const bounds = L.latLngBounds(stopPoints);
  const animate = !window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  map.fitBounds(bounds, { padding: [45, 45], maxZoom: 16, animate });
}

function showMapTool(mode) {
  const recovery = mode === "recovery";
  $("bus-tools").hidden = recovery;
  $("recovery-tools").hidden = !recovery;
  $("bus-tools-button").setAttribute("aria-pressed", String(!recovery));
  $("recovery-tools-button").setAttribute("aria-pressed", String(recovery));
  $("map-tools-body").scrollTop = 0;
}

function frameBusPoints(points, maxZoom) {
  map.invalidateSize({ pan: false });
  map.fitBounds(L.latLngBounds(points), {
    padding: [45, 45], maxZoom,
    animate: !window.matchMedia("(prefers-reduced-motion: reduce)").matches
  });
}

function updateRecoveryControls() {
  const selectedBreakdown = simulatedBreakdowns.has(selectedBusId);
  $("find-recovery").disabled = recoverySearchInProgress || !selectedBreakdown;
  if (recoverySearchInProgress) return;
  if (!selectedBreakdown && recoveryChoices.length) {
    recoveryChoices = [];
    recoveryLayer.clearLayers();
    $("journey-legend").hidden = true;
  }
  if (!selectedBreakdown && !$("recovery-results").querySelector(".recovery-start")) {
    $("recovery-results").replaceChildren(element("p", "Simulate a breakdown under Find buses to start.", "empty-detail recovery-start"));
  }
}

function routeEndpoints(route) {
  if (!route?.long) return null;
  const parts = route.long.split(/\s*(?:⇔|↔|<->)\s*/).map(value => value.trim()).filter(Boolean);
  return parts.length === 2 ? parts : null;
}

function popup(bus) {
  const vehicle = bus.vehicle || {};
  const position = positionFor(bus);
  const bearing = Number.isFinite(position.bearing) ? position.bearing : null;
  const direction = bearing === null ? "direction unavailable" : `${Math.round(bearing)}° ${compassDirection(bearing)}`;
        const route = routeFor(bus);
  const brokenDown = simulatedBreakdowns.has(bus.id);
  const speed = Number.isFinite(position.speed) ? `<div>Speed: ${(position.speed * 3.6).toFixed(1)} km/h</div>` : "";
  return `<div class="popup-title">Bus ${vehicle.vehicle?.label || vehicle.vehicle?.id || bus.id}</div>` +
    `<div>Route: ${route?.short || "not matched"}</div>` +
    (bus.simulated ? `<div class="popup-muted">${bus.id === SCENARIO_BUS.id ? "Repeatable incident vehicle" : "Simulated fleet vehicle"}</div>` : "") +
    `<div>Heading: ${direction}</div>` +
    speed +
    `<div>Next stop: ${stopName(vehicle.stopId)}</div>` +
    (brokenDown ? `<div class="breakdown-popup">BREAKDOWN SIMULATED</div>` : "") +
    `<div class="popup-muted">Position ${ageLabel(Number(vehicle.timestamp || 0))}</div>`;
}

function stopEventSeconds(update) {
  return Number(update.arrival?.time || update.departure?.time) || null;
}

function tripFor(bus) {
  const id = bus.vehicle?.trip?.tripId;
  return id ? trips.get(id) : null;
}

function busLabel(bus) {
  return bus.vehicle?.vehicle?.label || bus.vehicle?.vehicle?.id || bus.id;
}

function routeFor(bus) {
  if (bus?.simulated) return bus.route;
  const routeId = bus.vehicle?.trip?.routeId;
  return routeId ? routesById.get(routeId) || null : null;
}

function indexReportedRouteBuses() {
  reportedBusesByRoute = new Map();
  for (const bus of buses) {
    const route = routeFor(bus);
    if (!route) continue;
    const key = route.short.trim().toUpperCase();
    if (!reportedBusesByRoute.has(key)) reportedBusesByRoute.set(key, []);
    reportedBusesByRoute.get(key).push(bus);
  }
}

function routeGroup(shortName) {
  return routesByNumber.get(String(shortName).trim().toUpperCase());
}

function currentRouteBuses(group) {
  return routeFeedState === "available" && group ? reportedBusesByRoute.get(group.key) || [] : [];
}

function routeLiveLabel(routeBuses) {
  if (routeFeedState === "loading") return "Checking live buses…";
  if (routeFeedState === "stale") return "Live data is out of date";
  if (routeFeedState === "unavailable") return "Live feed unavailable";
  if (!routeBuses.length) return "No live buses reported";
  return `${routeBuses.length} live ${routeBuses.length === 1 ? "bus" : "buses"}`;
}

function routeMatchRank(group, query) {
  if (!query || group.key === query) return 0;
  if (group.key.startsWith(query)) {
    return /^[\s-]/.test(group.key.slice(query.length)) ? 1 : 2;
  }
  if (group.key.includes(query)) return 3;
  return group.endpoints.some(name => name.toUpperCase().includes(query)) ? 4 : Infinity;
}

function renderRouteSearch() {
  const query = $("route-search").value.trim().toUpperCase();
  const snapshot = [query, routeResultsLimit, routesByNumber, reportedBusesByRoute, routeCatalogState, routeFeedState];
  if (renderedRouteSearch?.every((value, index) => value === snapshot[index])) return;
  renderedRouteSearch = snapshot;
  const groups = Array.from(routesByNumber.values(), group => ({
    group,
    rank: routeMatchRank(group, query),
    routeBuses: currentRouteBuses(group)
  })).filter(match => Number.isFinite(match.rank))
    .sort((a, b) => a.rank - b.rank || b.routeBuses.length - a.routeBuses.length ||
      routeNumberOrder.compare(a.group.short, b.group.short));
  const results = $("route-results");
  const help = $("route-search-help");
  const more = $("route-results-more");
  const scrollTop = results.scrollTop;
  results.replaceChildren();
  const shown = groups.slice(0, routeResultsLimit);
  for (const { group, routeBuses } of shown) {
    const button = element("button", "", "route-result");
    button.type = "button";
    const name = element("strong", group.short);
    button.append(name, element("span", routeLiveLabel(routeBuses)),
      element("small", group.endpoints[0] || "Route details unavailable"));
    button.addEventListener("click", () => selectRoute(group.short));
    results.append(button);
  }
  results.scrollTop = scrollTop;
  more.hidden = shown.length === groups.length;
  help.textContent = routeCatalogState === "loading" ? "Loading routes…" :
    routeCatalogState === "unavailable" ? "Route catalog unavailable." :
    groups.length ? `Showing ${shown.length.toLocaleString()} of ${groups.length.toLocaleString()} ${groups.length === 1 ? "route" : "routes"}` :
    query ? "No routes match this search." : "No routes available.";
}

function selectRoute(shortName) {
  const group = routeGroup(shortName);
  if (!group) return;
  selectedRouteShort = group.short;
  selectedBusId = "";
  $("bus-search").value = "";
  const points = currentRouteBuses(group).map(positionFor)
    .filter(position => Number.isFinite(position?.latitude) && Number.isFinite(position?.longitude))
    .map(position => [position.latitude, position.longitude]);
  if (points.length) frameBusPoints(points, points.length === 1 ? Math.max(map.getZoom(), 15) : 14);
  render();
}

function renderRouteDetails() {
  const container = $("route-details");
  if (!selectedRouteShort) {
    container.replaceChildren();
    return;
  }
  const group = routeGroup(selectedRouteShort);
  if (!group) {
    container.replaceChildren();
    return;
  }
  const header = element("div", "", "route-detail-head");
  const heading = element("h3", `Route ${group.short}`);
  const clear = element("button", "Clear route", "clear-route");
  clear.type = "button";
  clear.addEventListener("click", () => {
    selectedRouteShort = "";
    $("route-search").value = "";
    routeResultsLimit = ROUTE_RESULTS_PAGE_SIZE;
    $("route-results").scrollTop = 0;
    render();
  });
  header.append(heading, clear);
  const list = element("ul", "", "variant-list");
  for (const endpoints of group.endpoints) list.append(element("li", endpoints));
  const routeBuses = currentRouteBuses(group);
  if (!routeBuses.length) {
    container.replaceChildren(header, list, element("p", routeLiveLabel(routeBuses), "muted"));
    return;
  }
  const busTitle = element("h3", routeLiveLabel(routeBuses));
  const vehicles = element("div", "", "route-vehicles");
  for (const bus of routeBuses.slice(0, 40)) {
    const status = simulatedBreakdowns.has(bus.id) ? " · BREAKDOWN (SIMULATED)" : ` · ${ageLabel(Number(bus.vehicle.timestamp || 0))}`;
    const button = element("button", `${busLabel(bus)}${status}`, "vehicle-result");
    button.addEventListener("click", () => {
      selectedBusId = bus.id;
      $("bus-search").value = busLabel(bus);
      document.querySelector(".incident-menu").open = true;
      const position = positionFor(bus);
      frameBusPoints([[position.latitude, position.longitude]], Math.max(map.getZoom(), 16));
      render();
      markers.get(bus.id)?.openPopup();
    });
    vehicles.append(button);
  }
  if (routeBuses.length > 40) vehicles.append(element("p", `+ ${routeBuses.length - 40} more buses on this route.`, "muted"));
  container.replaceChildren(header, list, busTitle, vehicles);
}

function fillSearchOptions() {
  const input = $("bus-search");
  const query = input.value.trim().toUpperCase();
  const matches = [...buses, ...simBuses].filter(bus => busLabel(bus).toUpperCase().includes(query));
  $("bus-options").replaceChildren(...matches.slice(0, 30).map(bus => {
    const option = document.createElement("option");
    option.value = busLabel(bus);
    const route = bus.vehicle.trip?.routeId;
    option.label = bus.simulated ? `${busLabel(bus)} · simulated service` : route ? `${busLabel(bus)} · ${route}` : busLabel(bus);
    return option;
  }));
}

function selectBus() {
  const query = $("bus-search").value.trim().toUpperCase();
  const match = [...buses, ...simBuses].find(bus => busLabel(bus).toUpperCase() === query || bus.id.toUpperCase() === query);
  if (!match) {
    const count = [...buses, ...simBuses].filter(bus => busLabel(bus).toUpperCase().includes(query)).length;
    $("search-help").textContent = query.length < 3 ? "Enter at least three characters of the registration number." :
      count ? "Choose a registration from the suggestions." : "Bus not found.";
    return;
  }
  selectedBusId = match.id;
  if (match.simulated) $("show-live-buses").checked = false;
  document.querySelector(".incident-menu").open = true;
  const pos = positionFor(match);
  frameBusPoints([[pos.latitude, pos.longitude]], Math.max(map.getZoom(), 16));
  render();
  markers.get(match.id)?.openPopup();
}

function renderSelectedBus(bus) {
  const container = $("selected-details"), stops = $("selected-stops");
  container.replaceChildren();
  stops.replaceChildren();
  if (!bus) {
    updateIncidentControls(null);
    return;
  }

  const vehicle = bus.vehicle;
  const route = routeFor(bus);
  const position = positionFor(bus);
  const breakdown = simulatedBreakdowns.get(bus.id);
  const nearby = closestStaticStop(position.latitude, position.longitude);
  const nearStop = nearby && map.distance([position.latitude, position.longitude], [nearby.lat, nearby.lon]) <= 350
    ? nearby.name : "";
  const timestamp = Number(vehicle.timestamp);
  const age = !bus.simulated && timestamp > 0 ? ageLabel(timestamp) : "";
  const heading = element("h3", busLabel(bus));
  const details = document.createElement("dl");
  const fields = [["Route", route?.short || "Unknown"]];
  if (route?.long) fields.push(["Stops at each end", route.long]);
  if (nearStop || age) fields.push([
    breakdown ? "Breakdown location" : bus.simulated ? "Simulated position" : "Last known position",
    [nearStop && `Near ${nearStop}`, !breakdown && age].filter(Boolean).join(" · ") || "Pinned on the map"
  ]);
  if (bus.simulated) container.append(element("p", "Simulated bus", "vehicle-status"));
  for (const [label, value] of fields) details.append(element("dt", label), element("dd", value));
  container.prepend(heading);
  container.append(details);
  $("search-help").textContent = "";

  if (!breakdown) {
    const now = Date.now() / 1000;
    const updates = (tripFor(bus)?.stopTimeUpdate || [])
      .filter(stop => {
        const time = stopEventSeconds(stop);
        return !time || time >= now;
      });
    if (updates.every(stop => stop.stopSequence != null)) {
      updates.sort((a, b) => Number(a.stopSequence) - Number(b.stopSequence));
    }
    if (updates.length) {
      const stopList = element("ol", "", "stop-list");
      for (const stop of updates.slice(0, 10)) {
        const time = stopEventSeconds(stop);
        const item = element("li", stopName(stop.stopId));
        item.append(element("span", time ? `Est. ${bengaluruTime(time)} IST` : "Time unavailable", "stop-time"));
        stopList.append(item);
      }
      stops.append(element("h3", "Upcoming stops"), stopList);
    } else if (bus.simulated) {
      const next = bus.stops[bus.nextStopIndex % bus.stops.length];
      const stop = closestStaticStop(next[0], next[1]);
      if (stop) stops.append(element("h3", "Next simulated stop"), element("p", stop.name, "muted"));
    } else {
      const reportedStop = stopsById.get(String(vehicle.stopId ?? ""));
      if (reportedStop && reportedStop !== nearStop) {
        details.append(element("dt", "Reported stop"), element("dd", reportedStop));
      }
      stops.append(element("p", "No upcoming stop times available.", "muted"));
    }
  }

  const tripRoute = vehicle.trip?.routeId;
  const peers = tripRoute ? [...buses, ...simBuses].filter(other => {
    if (other.id === bus.id) return false;
    const otherRoute = routeFor(other);
    return route && otherRoute ? otherRoute.short === route.short : other.vehicle.trip?.routeId === tripRoute;
  }) : [];
  if (peers.length) {
    const list = element("ul", "", "peer-list");
    for (const peer of peers.slice(0, 5)) {
      const status = simulatedBreakdowns.has(peer.id) ? " · simulated breakdown" : peer.simulated ? " · simulated" : "";
      const button = element("button", `${busLabel(peer)}${status}`, "vehicle-result");
      button.type = "button";
      button.addEventListener("click", () => {
        $("bus-search").value = busLabel(peer);
        selectBus();
      });
      const item = document.createElement("li");
      item.append(button);
      list.append(item);
    }
    stops.append(element("h3", "Other buses on this route"), list);
  }
  updateIncidentControls(bus);
}

function updateIncidentControls(bus = findBusById(selectedBusId)) {
  const selected = bus && bus.id === selectedBusId ? bus : null;
  if (selected?.id === SCENARIO_BUS.id && staticStops.length) {
    void Promise.all([ensureCRecoveryEngine(), ensureTransitSchedule()]).catch(() => {});
  }
  const incident = selected ? simulatedBreakdowns.get(selected.id) : null;
  $("simulate-breakdown").disabled = !selected || Boolean(incident);
  $("clear-breakdown").hidden = !incident;
  const help = $("incident-help");
  help.hidden = Boolean(selected && !incident);
  help.textContent = incident ? "Breakdown simulated." : "Select a bus first.";
}

function compassDirection(degrees) {
  return ["N", "NE", "E", "SE", "S", "SW", "W", "NW"][Math.round(degrees / 45) % 8];
}

function render() {
  const center = map.getCenter();
  const bounds = map.getBounds();
  const highlightedRoute = currentRouteBuses(routeGroup(selectedRouteShort)).length ? selectedRouteShort.toUpperCase() : "";
  const candidates = ($("show-live-buses").checked ? buses : []).map(bus => {
    const position = positionFor(bus);
    if (!Number.isFinite(position.latitude) || !Number.isFinite(position.longitude)) return null;
    if (!bounds.contains([position.latitude, position.longitude])) return null;
    return { ...bus, position, distance: map.distance(center, [position.latitude, position.longitude]) };
  }).filter(Boolean);
  if ($("show-scenario-bus")?.checked) for (const bus of simBuses) {
    const position = positionFor(bus);
    if (Number.isFinite(position.latitude) && bounds.contains([position.latitude, position.longitude])) {
      candidates.push({ ...bus, position, distance: map.distance(center, [position.latitude, position.longitude]) });
    }
  }
  candidates.sort((a, b) => a.distance - b.distance);
  const nearby = candidates.slice(0, 100);

  layer.clearLayers();
  markers = new Map();
  for (const bus of nearby) {
    const position = bus.position;
    const bearing = Number.isFinite(position.bearing) ? position.bearing : 0;
    const route = routeFor(bus);
    const routeActive = Boolean(highlightedRoute && route?.short.trim().toUpperCase() === highlightedRoute);
    const vehicleSelected = bus.id === selectedBusId;
    const brokenDown = simulatedBreakdowns.has(bus.id);
    const markerClass = brokenDown ? "broken-down" : vehicleSelected ? "selected" : routeActive ? "route-active" : highlightedRoute ? "route-dim" : "";
    const marker = L.marker([position.latitude, position.longitude], {
      icon: L.divIcon({
        className: "bus-marker",
        html: `<span class="bus-arrow ${markerClass}" data-route="${brokenDown ? "BREAKDOWN" : routeActive ? route.short : ""}" style="--bearing:${bearing}deg" aria-label="${brokenDown ? "Simulated breakdown" : route?.short || "Bus"} heading ${compassDirection(bearing)}"></span>`,
        iconSize: brokenDown ? [64, 54] : vehicleSelected ? [42, 42] : routeActive ? [56, 54] : [26, 26],
        iconAnchor: brokenDown ? [32, 32] : vehicleSelected ? [21, 21] : routeActive ? [28, 32] : [13, 13]
      }),
      title: `${busLabel(bus)}${brokenDown ? " · breakdown simulated" : ""}`
    }).bindPopup(popup(bus));
    marker.on("click", () => {
      selectedBusId = bus.id;
      if (bus.simulated) $("show-live-buses").checked = false;
      $("bus-search").value = busLabel(bus);
      document.querySelector(".incident-menu").open = true;
      if ($("bus-tools").hidden) showMapTool("bus");
      if (bus.simulated) render();
      renderSelectedBus(bus);
      const icon = marker.getElement()?.querySelector(".bus-arrow");
      icon?.classList.remove("route-active", "route-dim");
      icon?.classList.add("selected");
    });
    marker.addTo(layer);
    markers.set(bus.id, marker);
  }

  renderSelectedBus(findBusById(selectedBusId));
  renderRouteSearch();
  renderRouteDetails();
  updateRecoveryControls();
  renderStopLayer();
}

async function refresh() {
  if (requestInFlight) return;
  requestInFlight = true;
  $("refresh").disabled = true;
  $("feed-state").classList.remove("error");
  $("feed-state").textContent = "Updating positions…";
  try {
    const [statusResponse, vehicleResponse, tripResponse] = await Promise.all([
      fetch(`${FEED}status.json`, { cache: "no-store" }),
      fetch(`${FEED}vehicle_positions.json`, { cache: "no-store" }),
      fetch(`${FEED}trip_updates.json`, { cache: "no-store" })
    ]);
    if (!statusResponse.ok || !vehicleResponse.ok || !tripResponse.ok) throw new Error(`Feed request failed (${statusResponse.status}/${vehicleResponse.status}/${tripResponse.status})`);
    const [status, feed, tripFeed] = await Promise.all([statusResponse.json(), vehicleResponse.json(), tripResponse.json()]);
    buses = (feed.entity || []).filter(entity => entity.vehicle?.position).map(entity => ({ id: entity.id, vehicle: entity.vehicle }));
    trips = new Map((tripFeed.entity || []).filter(entity => entity.tripUpdate?.trip?.tripId)
      .map(entity => [entity.tripUpdate.trip.tripId, entity.tripUpdate]));
    liveBusesByTrip = new Map();
    for (const bus of buses) {
      const tripId = bus.vehicle?.trip?.tripId;
      if (!tripId) continue;
      const previous = liveBusesByTrip.get(tripId);
      if (!previous || Number(bus.vehicle.timestamp || 0) > Number(previous.vehicle.timestamp || 0)) liveBusesByTrip.set(tripId, bus);
    }
    const newest = Number(status.newest_fix || status.feed_time || feed.header?.timestamp || 0);
    const age = Math.max(0, Math.floor(Date.now() / 1000 - newest));
    routeFeedState = age > 180 ? "stale" : "available";
    indexReportedRouteBuses();
    $("feed-state").textContent = age > 180 ? `Feed is stale (${ageLabel(newest)}).` : `Feed updated · ${ageLabel(newest)} newest fix`;
    if (age > 180) $("feed-state").classList.add("error");
    render();
    if (selectedBusId && !findBusById(selectedBusId)) {
      selectedBusId = "";
      renderSelectedBus(null);
      $("search-help").textContent = "Selected bus is no longer present in the current feed.";
    }
  } catch (error) {
    routeFeedState = "unavailable";
    $("feed-state").textContent = "";
    $("feed-state").classList.remove("error");
    render();
  } finally {
    requestInFlight = false;
    $("refresh").disabled = false;
  }
}

async function loadRouteCatalog() {
  const [routeResponse, stopResponse, stopRows] = await Promise.all([
    fetch("routes.json", { cache: "no-cache" }),
    fetch("stops.json", { cache: "no-cache" }),
    inflateJsonGzip("stops-map.json.gz")
  ]);
  if (!routeResponse.ok) throw new Error(`Route catalog request failed (${routeResponse.status})`);
  if (!stopResponse.ok) throw new Error(`Stop-name catalog request failed (${stopResponse.status})`);
  const [catalog, stopCatalog] = await Promise.all([routeResponse.json(), stopResponse.json()]);
  routesById = new Map(catalog.map(route => [route.id, route]));
  routesByNumber = new Map();
  for (const route of catalog) {
    const short = route.short.trim();
    if (!short) continue;
    const key = short.toUpperCase();
    if (!routesByNumber.has(key)) routesByNumber.set(key, { key, short, endpoints: [] });
    const endpoints = routesByNumber.get(key).endpoints;
    if (route.long && !endpoints.includes(route.long)) endpoints.push(route.long);
  }
  routeCatalogState = "available";
  indexReportedRouteBuses();
  stopsById = new Map(stopCatalog.map(stop => [String(stop.id), stop.name]));
  staticStops = stopRows.map(row => ({ id: String(row[0]), name: stopsById.get(String(row[0])) || row[1], lat: Number(row[2]), lon: Number(row[3]), parentId: String(row[4] || "") }));
  buildStopIndexes();
  render();
}

function simulateBreakdown() {
  const bus = findBusById(selectedBusId);
  if (!bus || simulatedBreakdowns.has(bus.id)) return;
  const position = bus.vehicle?.position || {};
  if (!Number.isFinite(position.latitude) || !Number.isFinite(position.longitude)) return;
  simulatedBreakdowns.set(bus.id, {
    latitude: position.latitude,
    longitude: position.longitude,
    startedAt: Date.now()
  });
  if (bus.simulated) $("destination-stop").value = "Indiranagara Metro Station";
  if (bus.simulated) $("show-live-buses").checked = false;
  recoveryChoices = [];
  recoveryLayer.clearLayers();
  $("journey-legend").hidden = true;
  $("recovery-results").replaceChildren();
  $("destination-help").hidden = true;
  showMapTool("recovery");
  $("recovery-tools-button").focus({ preventScroll: true });
  render();
  markers.get(bus.id)?.openPopup();
}

function clearBreakdown() {
  if (!selectedBusId) return;
  simulatedBreakdowns.delete(selectedBusId);
  recoveryChoices = [];
  recoveryLayer.clearLayers();
  $("journey-legend").hidden = true;
  render();
}

$("area").addEventListener("change", event => { userMovedMap = true; map.setView(areas[event.target.value], 13); });
$("refresh").addEventListener("click", refresh);
$("bus-tools-button").addEventListener("click", () => showMapTool("bus"));
$("recovery-tools-button").addEventListener("click", () => showMapTool("recovery"));
$("simulate-breakdown").addEventListener("click", simulateBreakdown);
$("clear-breakdown").addEventListener("click", clearBreakdown);
$("destination-stop").addEventListener("input", () => {
  $("destination-help").hidden = true;
  suggestDestinationStops();
});
$("destination-stop").addEventListener("keydown", event => { if (event.key === "Enter") findJourneyOptions(); });
$("find-recovery").addEventListener("click", findJourneyOptions);
$("route-search").addEventListener("input", () => {
  routeResultsLimit = ROUTE_RESULTS_PAGE_SIZE;
  $("route-results").scrollTop = 0;
  renderRouteSearch();
});
$("route-results-more").addEventListener("click", () => {
  const next = $("route-results").children.length;
  routeResultsLimit += ROUTE_RESULTS_PAGE_SIZE;
  renderRouteSearch();
  $("route-results").children[next]?.focus({ preventScroll: true });
  $("route-results").children[next]?.scrollIntoView({ block: "nearest" });
});
$("route-search").addEventListener("keydown", event => {
  if (event.key === "Enter") {
    const group = routeGroup($("route-search").value);
    if (group) selectRoute(group.short);
  }
});
$("bus-search").addEventListener("input", fillSearchOptions);
$("bus-search").addEventListener("change", selectBus);
$("bus-search").addEventListener("keydown", event => { if (event.key === "Enter") selectBus(); });
$("find-bus").addEventListener("click", selectBus);
$("show-stops").addEventListener("change", renderStopLayer);
$("show-live-buses").addEventListener("change", render);
$("show-scenario-bus").addEventListener("change", render);
map.on("dragstart", () => { userMovedMap = true; });
map.on("zoomstart", () => { userMovedMap = true; });
map.on("moveend", render);
$("basemap-mode").addEventListener("change", updateBasemapMode);
updateBasemapMode();
loadBundledBasemap();
requestUserLocation();
refresh();
loadRouteCatalog().catch(error => {
  routeCatalogState = "unavailable";
  renderRouteSearch();
  console.error("Route catalog failed to load", error);
});
window.setInterval(refresh, 30000);
