import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { _expireMemoryFresh, _resetMemory, STALE_HOLD_S } from "../src/cache";
import { USER_AGENT } from "../src/http";
import { mapPota, parsePotaTime, stateOf } from "../src/feeds/pota";
import { SPOTS_NOW_MS, clearCaches, expectEnvelope, fx, get, stubFetch, type Reply, type Upstream } from "./helpers";

const NOW_S = SPOTS_NOW_MS / 1000;
const MAX = 4096;
const HOST = "https://api.pota.app/";
let up: Upstream;
let override: Reply | undefined;

beforeEach(async () => {
  override = undefined;
  up = stubFetch((url) => (url.startsWith(HOST) ? (override ?? { body: fx.pota() }) : undefined));
  _resetMemory();
  await clearCaches(["/v1/pota"]);
  vi.useFakeTimers({ toFake: ["Date"] });
  vi.setSystemTime(new Date(SPOTS_NOW_MS));
});
afterEach(() => {
  vi.unstubAllGlobals();
  vi.useRealTimers();
});

const potaCalls = () => up.calls.filter((c) => c.url.startsWith(HOST)).length;
const calls = (b: any) => b.spots.map((s: any) => s.call);
const iso = (ms: number) => new Date(ms).toISOString().slice(0, 19); // POTA style, no Z

describe("mapPota (POTA activator spots, 2026-12-13 capture)", () => {
  it("maps fields, newest first, drops spots older than 30 min", () => {
    const { spots } = mapPota(fx.pota(), NOW_S);
    // fixture holds 15 spots; WD6UCK at 22:29:32 is 30m28s old at 23:00:00 -> dropped
    expect(spots).toHaveLength(14);
    expect(spots.map((s) => s.time)).toEqual([...spots.map((s) => s.time)].sort((a, b) => b - a));
    expect(spots[0]).toEqual({
      call: "WC1D",
      ref: "US-0660",
      park: "Canaveral National Seashore",
      loc: "US-FL",
      st: "FL",
      freqKhz: 7068,
      mode: "CW",
      time: Date.UTC(2026, 11, 13, 22, 59, 9) / 1000,
      src: "RBN",
      comment: "RBN 24 dB 21 WPM via WZ7I-#",
    });
    expect(spots.find((s) => s.call === "AG4UI")).toMatchObject({
      park: "Draper Wildlife Management Area", // parkName is null upstream; name is used
      src: "RBN",
      comment: "RBN -15 dB via N7TUG-#",
      freqKhz: 14074,
      mode: "FT8",
    });
  });

  it("state only for US and CA; multi-park spots use the first; loc kept verbatim", () => {
    expect(stateOf("US-MS")).toBe("MS");
    expect(stateOf("CA-QC")).toBe("QC");
    expect(stateOf("JP-SM")).toBe("");
    expect(stateOf("AR-B")).toBe("");
    expect(stateOf("US-ID,US-UT")).toBe("ID");
    const m = mapPota(fx.pota(), NOW_S).spots;
    expect(m.find((s) => s.call === "KG7PRD")).toMatchObject({ loc: "US-ID,US-UT", st: "ID" });
    expect(m.find((s) => s.call === "JO4MJO/4")).toMatchObject({ loc: "JP-SM", st: "" });
  });

  it("trims strings, caps comment at 40, upper-cases mode, numeric-string frequency", () => {
    const raw = fx.pota();
    Object.assign(raw[0], { parkName: "  Fancy Park  ", comments: ` ${"x".repeat(60)} `, mode: "ft8", frequency: "14074.5", spotTime: "2026-12-13T22:59:30" });
    const s = mapPota(raw, NOW_S).spots[0];
    expect(s).toMatchObject({ park: "Fancy Park", mode: "FT8", freqKhz: 14074.5 });
    expect(s.comment).toBe("x".repeat(40));
  });

  it("spotTime without a zone is read as UTC; an explicit zone is respected", () => {
    expect(parsePotaTime("2026-12-13T22:54:28")).toBe(Date.UTC(2026, 11, 13, 22, 54, 28) / 1000);
    expect(parsePotaTime("2026-12-13T22:54:28Z")).toBe(Date.UTC(2026, 11, 13, 22, 54, 28) / 1000);
    expect(parsePotaTime("2026-12-13T17:54:28-05:00")).toBe(Date.UTC(2026, 11, 13, 22, 54, 28) / 1000);
    expect(parsePotaTime("soon")).toBe(0);
    expect(parsePotaTime(null)).toBe(0);
  });

  it("skips invalid and malformed records, keeps the rest", () => {
    const raw = fx.pota();
    raw[0].invalid = true;
    raw[1].frequency = null;
    raw[2].activator = "";
    raw[3].spotTime = "garbage";
    raw.push(null, "x", 5);
    expect(mapPota(raw, NOW_S).spots).toHaveLength(10);
  });

  it("empty array is valid; non-array throws", () => {
    expect(mapPota([], NOW_S)).toEqual({ spots: [] });
    expect(() => mapPota({ error: "x" }, NOW_S)).toThrow();
    expect(() => mapPota("<html>", NOW_S)).toThrow();
  });
});

describe("GET /v1/pota", () => {
  it("envelope, poll 60, small, newest first, no params -> everything (RBN included)", async () => {
    const res = await get("/v1/pota");
    const b = await expectEnvelope(res, 200, MAX);
    expect(b).toMatchObject({ v: 1, ts: NOW_S, poll: 60, stale: false });
    expect(res.headers.get("x-relay-cache")).toBe("miss");
    expect(b.spots).toHaveLength(14);
    expect(b.spots.some((s: any) => s.src === "RBN")).toBe(true);
    expect(Object.keys(b)).toEqual(["v", "ts", "poll", "stale", "spots"]);
  });

  it("sends the identifying User-Agent", async () => {
    await get("/v1/pota");
    expect(up.calls[0].headers.get("user-agent")).toBe(USER_AGENT);
  });

  it("caps at 20, newest first", async () => {
    override = { body: Array.from({ length: 30 }, (_, i) => ({ ...fx.pota()[0], activator: `K${i}AB`, spotTime: iso(SPOTS_NOW_MS - (i + 1) * 10_000) })) };
    const b = await expectEnvelope(await get("/v1/pota"), 200, MAX);
    expect(b.spots).toHaveLength(20);
    expect(calls(b).slice(0, 3)).toEqual(["K0AB", "K1AB", "K2AB"]);
  });

  it("rbn=0 drops RBN spots; rbn=1 and default keep them", async () => {
    const all = await expectEnvelope(await get("/v1/pota"), 200, MAX);
    const no = await expectEnvelope(await get("/v1/pota?rbn=0"), 200, MAX);
    expect(no.spots.every((s: any) => s.src !== "RBN")).toBe(true);
    expect(no.spots.length).toBeLessThan(all.spots.length);
    expect((await expectEnvelope(await get("/v1/pota?rbn=1"), 200, MAX)).spots).toEqual(all.spots);
  });

  it("bands=... uses the frequency (meters)", async () => {
    const b = await expectEnvelope(await get("/v1/pota?bands=40,17"), 200, MAX);
    expect(b.spots.length).toBeGreaterThan(0);
    for (const s of b.spots) expect((s.freqKhz >= 7000 && s.freqKhz <= 7300) || (s.freqKhz >= 18068 && s.freqKhz <= 18168)).toBe(true);
    const twenty = await expectEnvelope(await get("/v1/pota?bands=20m"), 200, MAX);
    expect(twenty.spots.length).toBeGreaterThan(0);
    for (const s of twenty.spots) expect(s.freqKhz >= 14000 && s.freqKhz <= 14350).toBe(true);
  });

  it("modes: exact, DATA group, SSB group (USB/LSB/PHONE)", async () => {
    const cw = await expectEnvelope(await get("/v1/pota?modes=CW"), 200, MAX);
    expect(cw.spots.length).toBeGreaterThan(0);
    expect(cw.spots.every((s: any) => s.mode === "CW")).toBe(true);
    const ft8 = await expectEnvelope(await get("/v1/pota?modes=ft8"), 200, MAX);
    expect(ft8.spots.length).toBeGreaterThan(0);
    expect(ft8.spots.every((s: any) => s.mode === "FT8")).toBe(true);
    const data = await expectEnvelope(await get("/v1/pota?modes=DATA"), 200, MAX);
    expect(data.spots.every((s: any) => ["FT8", "FT4"].includes(s.mode))).toBe(true);
    expect(data.spots.length).toBeGreaterThanOrEqual(ft8.spots.length);

    const raw = fx.pota();
    raw[0].mode = "USB";
    raw[1].mode = "LSB";
    raw[2].mode = "PHONE";
    override = { body: raw };
    _resetMemory();
    await clearCaches(["/v1/pota"]);
    const ssb = await expectEnvelope(await get("/v1/pota?modes=SSB"), 200, MAX);
    expect(ssb.spots.map((s: any) => s.mode)).toEqual(expect.arrayContaining(["USB", "LSB", "PHONE"]));
    expect(ssb.spots.some((s: any) => s.mode === "CW")).toBe(false);
  });

  it("filters combine", async () => {
    const b = await expectEnvelope(await get("/v1/pota?bands=20&modes=CW&rbn=0"), 200, MAX);
    expect(calls(b)).toEqual(["N6HU", "W6CSN", "K5OHY"]);
  });

  it("serve-time age: a spot ages out of an already-cached body", async () => {
    override = { body: [{ ...fx.pota()[0], spotTime: iso(SPOTS_NOW_MS - 29.5 * 60_000) }] };
    expect((await expectEnvelope(await get("/v1/pota"), 200, MAX)).spots).toHaveLength(1);
    vi.setSystemTime(new Date(SPOTS_NOW_MS + 59_000)); // still inside the 60 s TTL
    const res = await get("/v1/pota");
    expect(res.headers.get("x-relay-cache")).toBe("memory");
    expect((await expectEnvelope(res, 200, MAX)).spots).toEqual([]);
    expect(potaCalls()).toBe(1);
  });

  it("query params never cause extra upstream fetches", async () => {
    await get("/v1/pota");
    await get("/v1/pota?bands=20,40");
    await get("/v1/pota?modes=CW,SSB&rbn=0");
    _resetMemory(); // Cache API layer
    await get("/v1/pota?bands=40");
    expect(potaCalls()).toBe(1);
  });

  it("concurrent differently-filtered requests share one upstream fetch", async () => {
    const rs = await Promise.all([get("/v1/pota"), get("/v1/pota?rbn=0"), get("/v1/pota?bands=20")]);
    for (const r of rs) await expectEnvelope(r, 200, MAX);
    expect(potaCalls()).toBe(1);
  });

  it("TTL: a request inside 60 s is cached; after 60 s it refetches", async () => {
    await get("/v1/pota");
    vi.setSystemTime(new Date(SPOTS_NOW_MS + 30_000));
    const res = await get("/v1/pota");
    expect(res.headers.get("x-relay-cache")).toBe("memory");
    expect((await expectEnvelope(res, 200, MAX)).poll).toBe(60);
    expect(potaCalls()).toBe(1);
    vi.setSystemTime(new Date(SPOTS_NOW_MS + 61_000));
    _expireMemoryFresh();
    await get("/v1/pota");
    expect(potaCalls()).toBe(2);
  });

  it.each<[string, Reply]>([
    ["HTTP 500", { status: 500, body: "boom" }],
    ["network error", "neterr"],
    ["malformed body", { body: "<html>oops" }],
    ["wrong shape", { body: { message: "Internal server error" } }],
  ])("upstream %s after a good fetch -> last good, stale:true, original ts", async (_n, reply) => {
    const good = await expectEnvelope(await get("/v1/pota"), 200, MAX);
    override = reply;
    _expireMemoryFresh();
    vi.setSystemTime(new Date(SPOTS_NOW_MS + 61_000)); // spots still < 30 min old
    const res = await get("/v1/pota?rbn=0");
    const stale = await expectEnvelope(res, 200, MAX);
    expect(res.headers.get("x-relay-cache")).toBe("stale");
    expect(stale).toMatchObject({ stale: true, ts: good.ts, poll: 60 });
    expect(stale.spots.length).toBeGreaterThan(0);
    expect(stale.spots.every((s: any) => s.src !== "RBN")).toBe(true);
    // held for STALE_HOLD_S: no hammering of a failing upstream
    const n = potaCalls();
    vi.setSystemTime(new Date(SPOTS_NOW_MS + (61 + STALE_HOLD_S - 5) * 1000));
    await get("/v1/pota");
    expect(potaCalls()).toBe(n);
  });

  it("upstream failure with nothing cached -> 503 envelope", async () => {
    override = { status: 500, body: "boom" };
    const b = await expectEnvelope(await get("/v1/pota"), 503);
    expect(b).toMatchObject({ v: 1, poll: 60, stale: true });
    expect(b.error).toBeTruthy();
  });

  it.each(["bands=99", "bands=abc", "rbn=2", "modes=a-b", "bands=20,0"])("bad query %s -> 400, no upstream call", async (q) => {
    const b = await expectEnvelope(await get(`/v1/pota?${q}`), 400);
    expect(b.error).toBeTruthy();
    expect(potaCalls()).toBe(0);
  });
});
