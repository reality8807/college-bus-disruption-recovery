"use strict";

// Store road vertices in Web Mercator world coordinates and index nearby lines.
const BASEMAP_CELL_COUNT = 16384;
const BASEMAP_TILE_SIZE = 256;
const BASEMAP_ROAD_STYLES = [
  { minZoom: 0, color: "#d9a76e", width: 2.2 },
  { minZoom: 12, color: "#e1c5a0", width: 1.7 },
  { minZoom: 14, color: "#b7bec0", width: 1.1 },
  { minZoom: 16, color: "#d5dada", width: 0.9 }
];

function basemapProject(lat, lon) {
  const sine = Math.sin(lat * Math.PI / 180);
  return [(lon + 180) / 360, 0.5 - Math.log((1 + sine) / (1 - sine)) / (4 * Math.PI)];
}

function makeBundledBasemap(rows, places, options) {
  const cells = new Map();
  const bounds = { left: Infinity, top: Infinity, right: -Infinity, bottom: -Infinity };
  for (const [level, ...coordinates] of rows) {
    const points = new Float64Array(coordinates.length);
    let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity;
    for (let i = 0; i < coordinates.length; i += 2) {
      const [x, y] = basemapProject(coordinates[i] / 100000, coordinates[i + 1] / 100000);
      points[i] = x;
      points[i + 1] = y;
      left = Math.min(left, x);
      top = Math.min(top, y);
      right = Math.max(right, x);
      bottom = Math.max(bottom, y);
    }
    const road = { level, points };
    const firstX = Math.floor(left * BASEMAP_CELL_COUNT);
    const firstY = Math.floor(top * BASEMAP_CELL_COUNT);
    const lastX = Math.floor(right * BASEMAP_CELL_COUNT);
    const lastY = Math.floor(bottom * BASEMAP_CELL_COUNT);
    bounds.left = Math.min(bounds.left, firstX);
    bounds.top = Math.min(bounds.top, firstY);
    bounds.right = Math.max(bounds.right, lastX);
    bounds.bottom = Math.max(bounds.bottom, lastY);
    for (let y = firstY; y <= lastY; y++) {
      for (let x = firstX; x <= lastX; x++) {
        const key = y * BASEMAP_CELL_COUNT + x;
        if (!cells.has(key)) cells.set(key, []);
        cells.get(key).push(road);
      }
    }
  }
  const labels = places.map(({ name, lat, lon }) => ({ name, point: basemapProject(lat, lon) }));

  const layer = L.gridLayer(options);
  layer.createTile = ({ x, y, z }) => {
    const tile = document.createElement("canvas");
    tile.width = tile.height = BASEMAP_TILE_SIZE;
    const ctx = tile.getContext("2d");
    ctx.fillStyle = "#f0f2ef";
    ctx.fillRect(0, 0, BASEMAP_TILE_SIZE, BASEMAP_TILE_SIZE);
    const scale = 2 ** z;
    const margin = 3 / BASEMAP_TILE_SIZE;
    const left = Math.max(bounds.left, Math.floor((x - margin) * BASEMAP_CELL_COUNT / scale));
    const top = Math.max(bounds.top, Math.floor((y - margin) * BASEMAP_CELL_COUNT / scale));
    const right = Math.min(bounds.right, Math.floor((x + 1 + margin) * BASEMAP_CELL_COUNT / scale));
    const bottom = Math.min(bounds.bottom, Math.floor((y + 1 + margin) * BASEMAP_CELL_COUNT / scale));
    const roads = new Set();
    for (let row = top; row <= bottom; row++) {
      for (let col = left; col <= right; col++) {
        for (const road of cells.get(row * BASEMAP_CELL_COUNT + col) || []) roads.add(road);
      }
    }
    ctx.lineCap = ctx.lineJoin = "round";
    for (let level = BASEMAP_ROAD_STYLES.length - 1; level >= 0; level--) {
      const style = BASEMAP_ROAD_STYLES[level];
      if (z < style.minZoom) continue;
      ctx.beginPath();
      for (const road of roads) {
        if (road.level !== level) continue;
        const p = road.points;
        ctx.moveTo((p[0] * scale - x) * BASEMAP_TILE_SIZE, (p[1] * scale - y) * BASEMAP_TILE_SIZE);
        for (let i = 2; i < p.length; i += 2) {
          ctx.lineTo((p[i] * scale - x) * BASEMAP_TILE_SIZE, (p[i + 1] * scale - y) * BASEMAP_TILE_SIZE);
        }
      }
      ctx.strokeStyle = style.color;
      ctx.lineWidth = style.width + Math.max(0, z - 15) * 0.35;
      ctx.stroke();
    }
    if (z >= 12 && z <= 16) {
      ctx.font = "600 12px system-ui, sans-serif";
      ctx.textAlign = "center";
      ctx.strokeStyle = "#f0f2ef";
      ctx.lineWidth = 3;
      ctx.fillStyle = "#384b50";
      for (const { name, point } of labels) {
        const px = (point[0] * scale - x) * BASEMAP_TILE_SIZE;
        const py = (point[1] * scale - y) * BASEMAP_TILE_SIZE;
        if (px < -70 || px > 326 || py < 0 || py > 270) continue;
        ctx.strokeText(name, px, py);
        ctx.fillText(name, px, py);
      }
    }
    return tile;
  };
  return layer;
}
