import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { _expireMemoryFresh, _resetMemory, STALE_HOLD_S } from "../src/cache";
import { USER_AGENT, UPSTREAM_TIMEOUT_MS } from "../src/http";
import { roundCoord } from "../src/geo";
import { clearCaches, expectEnvelope, fx, get, okRoute, start, stubFetch, type Reply, type Route, type Upstream } from "./helpers";

const KEYS = [
  "/v1/wx?lat=40.71&lon=-74.01&units=us",
  "/v1/wx?lat=40.71&lon=-74.01&units=si",
  "/v1/alerts?lat=40.71&lon=-74.01",
  "/v1/alerts?lat=28.8&lon=-81.27",
  "/v1/alerts?lat=28.80&lon=-81.27",
  "/v1/alerts?lat=51.50&lon=-0.12",
  "/v1/bands",
  "/v1/space",
  "/v1/firmware/beta.json",
  "/v1/firmware/stable.json",
];

let up: Upstream;
/** Per-host override; anything else falls through to the real fixtures. */
let override: Route = () => undefined;

beforeEach(async () => {
  override = () => undefined;
  up = stubFetch((url) => override(url) ?? okRoute(url));
  _resetMemory();
  await clearCaches(KEYS);
});

afterEach(() => {
  vi.unstubAllGlobals();
  vi.useRealTimers();
});

const callsTo = (prefix: string) => up.calls.filter((c) => c.url.startsWith(prefix)).length;
const failAll = (r: Reply) => (override = (url) => (url.startsWith("https://github.com/") || url.includes("weather.gov") || url.includes("open-meteo") || url.includes("hamqsl") || url.includes("swpc") ? r : undefined));

/** Cases run against every data endpoint. */
const FEEDS = [
  { name: "wx", path: "/v1/wx?lat=40.71&lon=-74.01", host: "https://api.open-meteo.com/", ttl: 600, key: "cur" },
  { name: "alerts", path: "/v1/alerts?lat=40.71&lon=-74.01", host: "https://api.weather.gov/", ttl: 180, key: "alerts" },
  { name: "bands", path: "/v1/bands", host: "https://www.hamqsl.com/", ttl: 3600, key: "bands" },
  { name: "space", path: "/v1/space", host: "https://services.swpc.noaa.gov/", ttl: 900, key: "xray" },
  { name: "firmware", path: "/v1/firmware/stable.json", host: "https://github.com/", ttl: 60, key: "sha256" },
];

describe("entry module", () => {
  it("exports only the default handler (workerd treats named exports as entrypoints)", async () => {
    const mod = await import("../src/index");
    expect(Object.keys(mod)).toEqual(["default"]);
  });
});

describe.each(FEEDS)("GET $path", (f) => {
  it("fresh build: envelope, poll = TTL (min 60), <= 1 KB, CORS", async () => {
    const res = await get(f.path);
    const body = await expectEnvelope(res);
    expect(body).toHaveProperty(f.key);
    expect(body.stale).toBe(false);
    expect(body.poll).toBe(Math.max(60, f.ttl));
    expect(Math.abs(body.ts - Date.now() / 1000)).toBeLessThan(5);
    expect(res.headers.get("x-relay-cache")).toBe("miss");
  });

  it("second request is served from cache; poll counts down to the expiry", async () => {
    vi.useFakeTimers({ toFake: ["Date"] });
    vi.setSystemTime(new Date("2026-12-08T03:17:00Z"));
    const first = await expectEnvelope(await get(f.path));
    const n = callsTo(f.host);
    vi.setSystemTime(new Date(Date.parse("2026-12-08T03:17:00Z") + 30_000));
    const res = await get(f.path);
    const second = await expectEnvelope(res);
    expect(callsTo(f.host)).toBe(n);
    expect(res.headers.get("x-relay-cache")).toBe("memory");
    expect(second.ts).toBe(first.ts);
    expect(second.poll).toBe(Math.max(60, f.ttl - 30));
  });

  it("Cache API layer serves when the isolate memory is empty", async () => {
    await get(f.path);
    const n = callsTo(f.host);
    _resetMemory();
    const res = await get(f.path);
    await expectEnvelope(res);
    expect(res.headers.get("x-relay-cache")).toBe("cache");
    expect(callsTo(f.host)).toBe(n);
  });

  it.each<[string, Reply]>([
    ["HTTP 500", { status: 500, body: "boom" }],
    ["timeout", "hang"],
    ["network error", "neterr"],
    ["malformed body", { body: "<html>oops" }],
  ])("upstream %s with nothing cached -> 503 envelope with error", async (_n, reply) => {
    failAll(reply);
    let res: Response;
    if (reply === "hang") {
      vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
      const r = start(f.path);
      await vi.advanceTimersByTimeAsync(UPSTREAM_TIMEOUT_MS);
      res = await r.finish();
    } else {
      res = await get(f.path);
    }
    const body = await expectEnvelope(res, 503);
    expect(body).toMatchObject({ v: 1, poll: 60, stale: true });
    expect(typeof body.error).toBe("string");
    expect(body.error.length).toBeGreaterThan(0);
  });

  it("upstream failure after a good fetch -> last good copy, stale:true, original ts, poll 60, held briefly", async () => {
    vi.useFakeTimers({ toFake: ["Date"] });
    const t0 = Date.parse("2026-12-08T03:17:00Z");
    vi.setSystemTime(new Date(t0));
    const good = await expectEnvelope(await get(f.path));

    failAll({ status: 500, body: "boom" });
    _expireMemoryFresh();
    vi.setSystemTime(new Date(t0 + (f.ttl + 1) * 1000));
    const res = await get(f.path);
    const stale = await expectEnvelope(res);
    expect(res.headers.get("x-relay-cache")).toBe("stale");
    expect(stale.stale).toBe(true);
    expect(stale.ts).toBe(good.ts);
    expect(stale.poll).toBe(60);
    const { ts: _a, poll: _b, stale: _c, ...goodRest } = good;
    const { ts: _d, poll: _e, stale: _f, ...staleRest } = stale;
    if (f.name === "firmware") delete goodRest.now;
    expect(staleRest).toEqual(goodRest);

    // Held for STALE_HOLD_S: a retry inside the hold does not hit the failing upstream again.
    const n = callsTo(f.host);
    vi.setSystemTime(new Date(t0 + (f.ttl + 1 + STALE_HOLD_S - 5) * 1000));
    expect((await expectEnvelope(await get(f.path))).stale).toBe(true);
    expect(callsTo(f.host)).toBe(n);

    // Upstream back: the next request after the hold is fresh again.
    override = () => undefined;
    vi.setSystemTime(new Date(t0 + (f.ttl + 2 + STALE_HOLD_S) * 1000));
    const back = await expectEnvelope(await get(f.path));
    expect(back.stale).toBe(false);
    expect(back.ts).toBeGreaterThan(good.ts);
  });

  it("concurrent misses share one upstream fetch", async () => {
    const [a, b] = await Promise.all([get(f.path), get(f.path)]);
    await expectEnvelope(a);
    await expectEnvelope(b);
    const perBuild = f.name === "space" ? 4 : 1;
    expect(callsTo(f.host)).toBe(perBuild);
  });
});

describe("lat/lon handling", () => {
  it.each([
    ["40.7128", "40.71"],
    ["40.715", "40.72"],
    ["-74.006", "-74.01"],
    ["-0.001", "0.00"],
    ["90", "90.00"],
    [" 12.3 ", "12.30"],
  ])("roundCoord(%j) -> %j", (raw, want) => {
    expect(roundCoord(raw, 90)).toBe(want);
  });

  it.each([
    "lat=&lon=1",
    "lon=1",
    "lat=1",
    "lat=abc&lon=1",
    "lat=91&lon=1",
    "lat=-90.5&lon=1",
    "lat=1&lon=181",
    "lat=1e1&lon=1",
    "lat=NaN&lon=1",
    "lat=Infinity&lon=1",
    "lat=0x10&lon=1",
    "lat=1,2&lon=1",
  ])("bad query %s -> 400 (wx and alerts), no upstream call", async (q) => {
    for (const p of ["/v1/wx", "/v1/alerts"]) {
      const body = await expectEnvelope(await get(`${p}?${q}`), 400);
      expect(body.error).toMatch(/lat/);
    }
    expect(up.calls).toHaveLength(0);
  });

  it("units other than us|si -> 400", async () => {
    const body = await expectEnvelope(await get("/v1/wx?lat=40.71&lon=-74.01&units=metric"), 400);
    expect(body.error).toMatch(/units/);
  });

  it("coordinates are rounded before the upstream call and share one cache entry", async () => {
    await get("/v1/wx?lat=40.7128&lon=-74.0060");
    await get("/v1/wx?lat=40.71&lon=-74.01");
    await get("/v1/wx?lat=40.709&lon=-74.012&units=us");
    expect(callsTo("https://api.open-meteo.com/")).toBe(1);
    const u = new URL(up.calls[0].url);
    expect(u.searchParams.get("latitude")).toBe("40.71");
    expect(u.searchParams.get("longitude")).toBe("-74.01");
    expect(up.calls[0].url).not.toContain("40.7128");
  });

  it("us and si are cached separately and map their own units", async () => {
    const us = await expectEnvelope(await get("/v1/wx?lat=40.71&lon=-74.01&units=us"));
    const si = await expectEnvelope(await get("/v1/wx?lat=40.71&lon=-74.01&units=si"));
    expect(us.cur.t).toBe(42);
    expect(si.cur.t).toBe(6);
    expect(callsTo("https://api.open-meteo.com/")).toBe(2);
  });
});

describe("/v1/alerts specifics", () => {
  it("sends the contact User-Agent and geo+json Accept to NWS", async () => {
    await get("/v1/alerts?lat=40.71&lon=-74.01");
    const c = up.calls.find((x) => x.url.startsWith("https://api.weather.gov/"))!;
    expect(c.headers.get("user-agent")).toBe(USER_AGENT);
    expect(c.headers.get("accept")).toBe("application/geo+json");
    expect(c.url).toBe("https://api.weather.gov/alerts/active?point=40.71,-74.01&status=actual&message_type=alert,update");
  });

  it("active alert and no alert", async () => {
    vi.useFakeTimers({ toFake: ["Date"] });
    vi.setSystemTime(new Date(Date.parse("2026-12-08T03:17:00Z")));   // the fixture's flood warning expires 2026-12-08T17:00Z
    const active = await expectEnvelope(await get("/v1/alerts?lat=28.80&lon=-81.27"));
    expect(active.alerts).toHaveLength(1);
    expect(active.alerts[0]).toMatchObject({ event: "FLOOD WARNING", sev: "Severe" });
    override = (url) => (url.startsWith("https://api.weather.gov/") ? { body: fx.nwsNone() } : undefined);
    expect((await expectEnvelope(await get("/v1/alerts?lat=40.71&lon=-74.01"))).alerts).toEqual([]);
  });

  it("point outside NWS coverage (400 out of bounds) -> 200 with no alerts", async () => {
    override = (url) => (url.startsWith("https://api.weather.gov/") ? { status: 400, body: fx.nwsOob() } : undefined);
    const body = await expectEnvelope(await get("/v1/alerts?lat=51.50&lon=-0.12"));
    expect(body).toMatchObject({ stale: false, alerts: [] });
  });

  it("other NWS 400s are failures", async () => {
    override = (url) => (url.startsWith("https://api.weather.gov/") ? { status: 400, body: { detail: "bad" } } : undefined);
    await expectEnvelope(await get("/v1/alerts?lat=40.71&lon=-74.01"), 503);
  });

  it("stale copy drops alerts that have ended since it was cached", async () => {
    vi.useFakeTimers({ toFake: ["Date"] });
    const t0 = Date.parse("2026-12-08T03:17:00Z");
    vi.setSystemTime(new Date(t0));
    override = (url) => (url.startsWith("https://api.weather.gov/") ? { body: fx.nwsWind() } : undefined); // ends 2026-12-09T19:00Z
    expect((await expectEnvelope(await get("/v1/alerts?lat=40.71&lon=-74.01"))).alerts).toHaveLength(1);
    override = (url) => (url.startsWith("https://api.weather.gov/") ? { status: 500, body: "" } : undefined);
    vi.setSystemTime(new Date("2026-12-09T20:00:00Z"));
    const stale = await expectEnvelope(await get("/v1/alerts?lat=40.71&lon=-74.01"));
    expect(stale).toMatchObject({ stale: true, alerts: [] });
  });
});

describe("/v1/space specifics", () => {
  it("optional products (1-minute Kp, scales) failing does not fail the feed", async () => {
    override = (url) => (url.endsWith("planetary_k_index_1m.json") || url.endsWith("noaa-scales.json") ? { status: 500, body: "" } : undefined);
    const body = await expectEnvelope(await get("/v1/space"));
    expect(body).toMatchObject({ stale: false, kp: 1, kpMax24: 3, g: 0, r: 0 });
  });

  it("required X-ray failing fails the feed", async () => {
    override = (url) => (url.endsWith("xrays-6-hour.json") ? { status: 500, body: "" } : undefined);
    await expectEnvelope(await get("/v1/space"), 503);
  });
});

describe("/v1/firmware/:channel.json", () => {
  const manifest = (extra: Record<string, unknown> = {}) => ({
    version: "0.3.0-beta.1",
    url: "https://github.com/RobP614/shack-board/releases/download/v0.3.0-beta.1/firmware.bin",
    sha256: "ABCDEF".padEnd(64, "0"),
    ...extra,
  });

  it("proxies the channels release manifest (validated, sha lower-cased, unknown fields dropped)", async () => {
    override = (url) => (url.startsWith("https://github.com/") ? { body: manifest({ now: true, junk: 1 }) } : undefined);
    const body = await expectEnvelope(await get("/v1/firmware/beta.json"));
    expect(up.calls[0].url).toBe("https://github.com/RobP614/shack-board/releases/download/channels/beta.json");
    const { v, ts: _t, poll, stale, ...m } = body;
    expect({ v, poll, stale }).toEqual({ v: 1, poll: 60, stale: false });
    expect(m).toEqual({ ...manifest(), sha256: "abcdef".padEnd(64, "0"), now: true });
  });

  it.each([
    ["now not exactly true", { now: "yes" }, false],
    ["bad version", { version: "v1" }, true],
    ["non-github url", { url: "https://evil.example/firmware.bin" }, true],
    ["http url", { url: "http://github.com/x/firmware.bin" }, true],
    ["short sha", { sha256: "abc" }, true],
  ])("%s", async (_n, extra, rejected) => {
    override = (url) => (url.startsWith("https://github.com/") ? { body: manifest(extra) } : undefined);
    const res = await get("/v1/firmware/stable.json");
    if (rejected) {
      await expectEnvelope(res, 503);
    } else {
      expect((await expectEnvelope(res)).now).toBeUndefined();
    }
  });

  it("a stale manifest never carries now:true", async () => {
    vi.useFakeTimers({ toFake: ["Date"] });
    const t0 = Date.parse("2026-12-08T03:17:00Z");
    vi.setSystemTime(new Date(t0));
    override = (url) => (url.startsWith("https://github.com/") ? { body: manifest({ now: true }) } : undefined);
    expect((await expectEnvelope(await get("/v1/firmware/beta.json"))).now).toBe(true);
    override = (url) => (url.startsWith("https://github.com/") ? { status: 404, body: "" } : undefined);
    vi.setSystemTime(new Date(t0 + 61_000));
    const stale = await expectEnvelope(await get("/v1/firmware/beta.json"));
    expect(stale).toMatchObject({ stale: true, version: "0.3.0-beta.1" });
    expect(stale.now).toBeUndefined();
  });

  it("unknown channel -> 404", async () => {
    await expectEnvelope(await get("/v1/firmware/nightly.json"), 404);
  });
});

describe("routing", () => {
  it("GET / lists the endpoints", async () => {
    const res = await get("/");
    expect(res.status).toBe(200);
    expect(((await res.json()) as { name: string }).name).toBe("shack-relay");
  });

  it("unknown path -> 404 envelope; trailing slash tolerated", async () => {
    await expectEnvelope(await get("/v2/wx"), 404);
    await expectEnvelope(await get("/v1/bands/"));
  });

  it("POST -> 405; OPTIONS -> 204 with CORS", async () => {
    await expectEnvelope(await get("/v1/bands", { method: "POST" }), 405);
    const res = await get("/v1/bands", { method: "OPTIONS" });
    expect(res.status).toBe(204);
    expect(res.headers.get("access-control-allow-origin")).toBe("*");
  });

  it("bands and space ignore query strings (one shared cache entry)", async () => {
    await get("/v1/bands?x=1");
    await get("/v1/bands?lat=40.71&lon=-74.01");
    expect(callsTo("https://www.hamqsl.com/")).toBe(1);
  });
});
