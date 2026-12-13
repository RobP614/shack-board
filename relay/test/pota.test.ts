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
    // fixture holds 15 spots; WD6UCK (22:29:32, 30m28s old) is too old; W6CSN, K5OHY and NI8M say QRT
    expect(spots).toHaveLength(11);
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
    expect(mapPota(raw, NOW_S).spots).toHaveLength(8); // NI8M (index 3) is a QRT spot anyway
  });

  it("empty array is valid; non-array throws", () => {
    expect(mapPota([], NOW_S)).toEqual({ spots: [] });
    expect(() => mapPota({ error: "x" }, NOW_S)).toThrow();
    expect(() => mapPota("<html>", NOW_S)).toThrow();
  });
});

describe("QRT (activation ended)", () => {
  const sp = (over: Record<string, unknown>) => ({ ...fx.pota()[0], ...over });
  it("drops a spot whose comment says QRT, any case, whole word only", () => {
    const raw = [
      sp({ activator: "A1AA", comments: "qrt tnx" }),
      sp({ activator: "A2AA", comments: "SRI MUST QRT to get back" }),
      sp({ activator: "A3AA", comments: "QRTING soon" }),
      sp({ activator: "A4AA", comments: "CQRT" }),
      sp({ activator: "A5AA", comments: `${"x ".repeat(25)}QRT` }), // QRT past the 40-char clip still counts
    ];
    expect(mapPota(raw, NOW_S).spots.map((s) => s.call).sort()).toEqual(["A3AA", "A4AA"]);
  });

  it("QRT as the newest spot ends the activation: older spots of that activator+park go too; other parks stay", () => {
    const t = (min: number) => iso(SPOTS_NOW_MS - min * 60_000);
    const raw = [
      sp({ activator: "K1XX/P", reference: "US-1111", comments: "QRT", spotTime: t(1) }),
      sp({ activator: "K1XX", reference: "US-1111", comments: "CQ", spotTime: t(5) }),
      sp({ activator: "K1XX", reference: "US-2222", comments: "CQ", spotTime: t(6) }),
      sp({ activator: "K2XX", reference: "US-3333", comments: "QRT", spotTime: t(7) }),
      sp({ activator: "K2XX", reference: "US-3333", comments: "back", spotTime: t(9) }),
    ];
    expect(mapPota(raw, NOW_S).spots.map((s) => `${s.call} ${s.ref}`)).toEqual(["K1XX US-2222"]);
  });

  it("a newer non-QRT spot keeps the activation alive (older QRT is history)", () => {
    const raw = [sp({ activator: "K3XX", comments: "CQ", spotTime: iso(SPOTS_NOW_MS - 60_000) }), sp({ activator: "K3XX", comments: "QRT", spotTime: iso(SPOTS_NOW_MS - 300_000) })];
    expect(mapPota(raw, NOW_S).spots.map((s) => s.comment)).toEqual(["CQ"]);
  });
});

describe("GET /v1/pota?calls= (watch list)", () => {
  const many = () =>
    Array.from({ length: 30 }, (_, i) => ({ ...fx.pota()[0], activator: `K${i}AB`, reference: `US-${1000 + i}`, comments: "CQ", source: "Web", spotTime: iso(SPOTS_NOW_MS - (i + 1) * 10_000) }));

  it("a watched spot that would be #25 by time is ranked first, flagged, and never cut by the cap", async () => {
    override = { body: many() };
    const b = await expectEnvelope(await get("/v1/pota?calls=k24ab"), 200, MAX);
    expect(b.spots).toHaveLength(20);
    expect(b.spots[0]).toMatchObject({ call: "K24AB", watch: true });
    expect(calls(b).slice(1, 4)).toEqual(["K0AB", "K1AB", "K2AB"]);
    expect(b.spots.filter((s: any) => s.watch)).toHaveLength(1);
    expect(b.spots.some((s: any) => s.call === "K19AB")).toBe(false); // pushed out instead
  });

  it("watched spots come first, newest first among themselves", async () => {
    override = { body: many() };
    const b = await expectEnvelope(await get("/v1/pota?calls=K27AB,K5AB,K28AB"), 200, MAX);
    expect(calls(b).slice(0, 4)).toEqual(["K5AB", "K27AB", "K28AB", "K0AB"]);
  });

  it("matches the base call ignoring /P /M /QRP, either direction", async () => {
    const raw = many();
    raw[3].activator = "W1ABC/P";
    raw[4].activator = "W1XYZ";
    override = { body: raw };
    const b = await expectEnvelope(await get("/v1/pota?calls=W1ABC,W1XYZ/QRP"), 200, MAX);
    expect(calls(b).slice(0, 2)).toEqual(["W1ABC/P", "W1XYZ"]);
    expect(b.spots[0].watch && b.spots[1].watch).toBe(true);
  });

  it("matches a park reference, case-insensitive, and any reference of a multi-park activation", async () => {
    const raw = many();
    raw[26].reference = "US-4398";
    raw[27].reference = "US-0001";
    raw[27].otherReferences = "US-4566 US-4578";
    raw[28].comments = "3-fer: US-9001 US-9002";
    override = { body: raw };
    const park = await expectEnvelope(await get("/v1/pota?calls=us-4398"), 200, MAX);
    expect(park.spots[0]).toMatchObject({ call: "K26AB", watch: true });
    const other = await expectEnvelope(await get("/v1/pota?calls=US-4578"), 200, MAX);
    expect(other.spots[0]).toMatchObject({ call: "K27AB", watch: true });
    const fromComment = await expectEnvelope(await get("/v1/pota?calls=US-9002"), 200, MAX);
    expect(fromComment.spots[0]).toMatchObject({ call: "K28AB", watch: true });
    // internal `more` list never leaks
    expect(JSON.stringify(other)).not.toContain('"more"');
  });

  it("calls= never filters, combines with other filters, and costs no upstream fetch", async () => {
    const plain = await expectEnvelope(await get("/v1/pota"), 200, MAX);
    const w = await expectEnvelope(await get("/v1/pota?calls=N6HU"), 200, MAX);
    expect([...calls(w)].sort()).toEqual([...calls(plain)].sort());
    expect(w.spots[0]).toMatchObject({ call: "N6HU", watch: true });
    expect(plain.spots.some((s: any) => "watch" in s)).toBe(false);
    const f = await expectEnvelope(await get("/v1/pota?calls=N6HU&modes=SSB"), 200, MAX);
    expect(f.spots.some((s: any) => s.call === "N6HU")).toBe(false); // filters still apply to watched spots
    expect(potaCalls()).toBe(1);
  });

  it.each(["calls=a!b", `calls=${"A1BC,".repeat(2)}x%20y`, "calls=TOOLONGCALLSIGN12"])("bad %s -> 400", async (q) => {
    await expectEnvelope(await get(`/v1/pota?${q}`), 400);
    expect(potaCalls()).toBe(0);
  });

  it("at most 30 entries are used", async () => {
    const list = Array.from({ length: 40 }, (_, i) => `K${i}AB`).join(",");
    override = { body: many() };
    const b = await expectEnvelope(await get(`/v1/pota?calls=${list}`), 200, MAX);
    expect(b.spots.every((s: any) => s.watch)).toBe(true);
    expect(b.spots).toHaveLength(20);
  });
});

describe("GET /v1/pota", () => {
  it("envelope, poll 60, small, newest first, no params -> everything (RBN included)", async () => {
    const res = await get("/v1/pota");
    const b = await expectEnvelope(res, 200, MAX);
    expect(b).toMatchObject({ v: 1, ts: NOW_S, poll: 60, stale: false });
    expect(res.headers.get("x-relay-cache")).toBe("miss");
    expect(b.spots).toHaveLength(11);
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
    expect(calls(b)).toEqual(["N6HU"]);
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
