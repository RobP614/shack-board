import { createExecutionContext, waitOnExecutionContext } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { expect, vi } from "vitest";
import worker from "../src/index";
import { freshKey, lastGoodKey } from "../src/cache";

import omUs from "./fixtures/openmeteo-nyc-us-raw.json";
import omSi from "./fixtures/openmeteo-nyc-si-raw.json";
import nwsNone from "./fixtures/nws-alerts-nyc-raw.json";
import nwsFlood from "./fixtures/nws-alerts-flood-warning-fl-raw.json";
import nwsWind from "./fixtures/nws-alerts-high-wind-watch-mt-raw.json";
import nwsOob from "./fixtures/nws-alerts-out-of-bounds-400-raw.json";
import kp3h from "./fixtures/swpc-noaa-planetary-k-index-raw.json";
import kp1m from "./fixtures/swpc-planetary_k_index_1m-raw.json";
import xray from "./fixtures/swpc-xrays-6-hour-raw.json";
import scales from "./fixtures/swpc-noaa-scales-raw.json";
import potaRaw from "./fixtures/pota-activator-raw.json";
import hamqthRaw from "./fixtures/hamqth-spots-raw.json";
import hamqsl from "./fixtures/hamqsl-solarxml-raw.xml?raw";

/** Deep copies so a test can mutate freely. */
export const fx = {
  omUs: () => structuredClone(omUs) as any,
  omSi: () => structuredClone(omSi) as any,
  nwsNone: () => structuredClone(nwsNone) as any,
  nwsFlood: () => structuredClone(nwsFlood) as any,
  nwsWind: () => structuredClone(nwsWind) as any,
  nwsOob: () => structuredClone(nwsOob) as any,
  kp3h: () => structuredClone(kp3h) as any,
  kp1m: () => structuredClone(kp1m) as any,
  xray: () => structuredClone(xray) as any,
  scales: () => structuredClone(scales) as any,
  hamqsl: (): string => hamqsl,
  pota: () => structuredClone(potaRaw) as any[],
  hamqth: () => structuredClone(hamqthRaw) as any,
};

/** Capture time of the raw fixtures (2026-12-08 03:17Z). */
export const FIXTURE_NOW_MS = Date.parse("2026-12-08T03:17:00Z");

/** Clock for the POTA / HamQTH tests: just after both captures (2026-12-13 22:59Z). */
export const SPOTS_NOW_MS = Date.parse("2026-12-13T23:00:00Z");

export type Reply = { status?: number; body: unknown } | "hang" | "neterr";
export type Route = (url: string) => Reply | undefined;

export interface Upstream {
  route: Route;
  calls: { url: string; headers: Headers }[];
}

/** Stub global fetch: `route` picks a reply per URL; unrouted URLs get 404. */
export function stubFetch(route: Route): Upstream {
  const up: Upstream = { route, calls: [] };
  vi.stubGlobal(
    "fetch",
    vi.fn((input: RequestInfo | URL, init?: RequestInit) => {
      const url = typeof input === "string" ? input : input instanceof URL ? input.href : input.url;
      up.calls.push({ url, headers: new Headers(init?.headers) });
      const r = up.route(url);
      if (r === "hang") {
        return new Promise<Response>((_, reject) => {
          init?.signal?.addEventListener("abort", () => reject(new DOMException("aborted", "AbortError")));
        });
      }
      if (r === "neterr") return Promise.reject(new TypeError("network connection lost"));
      if (!r) return Promise.resolve(new Response("not found", { status: 404 }));
      const text = typeof r.body === "string" ? r.body : JSON.stringify(r.body);
      return Promise.resolve(new Response(text, { status: r.status ?? 200 }));
    }),
  );
  return up;
}

/** Real-fixture replies for every upstream. */
export const okRoute: Route = (url) => {
  if (url.startsWith("https://api.open-meteo.com/")) return { body: url.includes("celsius") ? fx.omSi() : fx.omUs() };
  if (url.startsWith("https://api.weather.gov/")) return { body: fx.nwsFlood() };
  if (url === "https://www.hamqsl.com/solarxml.php") return { body: fx.hamqsl() };
  if (url.endsWith("/products/noaa-planetary-k-index.json")) return { body: fx.kp3h() };
  if (url.endsWith("/json/planetary_k_index_1m.json")) return { body: fx.kp1m() };
  if (url.endsWith("/json/goes/primary/xrays-6-hour.json")) return { body: fx.xray() };
  if (url.endsWith("/products/noaa-scales.json")) return { body: fx.scales() };
  if (url === "https://api.pota.app/spot/activator") return { body: fx.pota() };
  if (url.startsWith("https://www.hamqth.com/api/v2/spots")) return { body: fx.hamqth() };
  if (url.startsWith("https://github.com/")) {
    return { body: { version: "0.2.0", url: "https://github.com/RobP614/shack-board/releases/download/v0.2.0/firmware.bin", sha256: "a".repeat(64) } };
  }
  return undefined;
};

export async function get(path: string, init?: RequestInit): Promise<Response> {
  const ctx = createExecutionContext();
  const res = await worker.fetch(new Request(`https://relay.test${path}`, init), env, ctx);
  await waitOnExecutionContext(ctx); // let cache puts finish
  return res;
}

/** Start a request without awaiting (for fake-timer tests); finish() resolves the response. */
export function start(path: string): { finish: () => Promise<Response> } {
  const ctx = createExecutionContext();
  const pending = worker.fetch(new Request(`https://relay.test${path}`), env, ctx);
  return {
    finish: async () => {
      const res = await pending;
      await waitOnExecutionContext(ctx);
      return res;
    },
  };
}

export async function clearCaches(keys: string[]): Promise<void> {
  for (const k of keys) {
    await caches.default.delete(freshKey(k));
    await caches.default.delete(lastGoodKey(k));
  }
}

/** Contract envelope (ARCHITECTURE 7) and the 1 KB size limit. Returns the parsed body. */
export async function expectEnvelope(res: Response, status = 200, maxBytes = 1024): Promise<any> {
  expect(res.status).toBe(status);
  expect(res.headers.get("content-type")).toBe("application/json");
  expect(res.headers.get("access-control-allow-origin")).toBe("*");
  const text = await res.text();
  expect(new TextEncoder().encode(text).length).toBeLessThanOrEqual(maxBytes);
  const body = JSON.parse(text);
  expect(body.v).toBe(1);
  expect(Number.isInteger(body.ts)).toBe(true);
  expect(Number.isInteger(body.poll) && body.poll >= 60).toBe(true);
  expect(typeof body.stale).toBe("boolean");
  return body;
}
