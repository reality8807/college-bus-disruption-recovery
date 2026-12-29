import { cp, mkdir } from "node:fs/promises";

const output = new URL("./dist/", import.meta.url);
const browserAssets = [
  "index.html",
  "app.js",
  "styles.css",
  "basemap.js",
  "bmtc-engine.wasm",
  "basemap-roads.json.gz",
  "routes.json",
  "stops.json",
  "stops-map.json.gz",
  "street-network.bin.gz",
  "transit-index.json.gz",
  "vendor",
];

await mkdir(output, { recursive: true });
for (const asset of browserAssets) {
  await cp(new URL(asset, import.meta.url), new URL(asset, output), {
    recursive: true,
  });
}
