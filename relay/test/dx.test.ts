import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { _expireMemoryFresh, _resetMemory, STALE_HOLD_S } from "../src/cache";
import { USER_AGENT } from "../src/http";
import { DX_URL, mapDx } from "../src/feeds/dx";
import { callWatched, dxPart, prefixWatched } from "../src/feeds/spots";
import { SPOTS_NOW_MS, clearCaches, expectEnvelope, fx, get, stubFetch, type Reply, type Upstream } from "./helpers";

const NOW_S = SPOTS_NOW_MS / 1000;
const MAX = 4096;
const HOST = "https://www.hamqth.com/";
let up: Upstream;
let override: Reply | undefined;

beforeEach(async () => {
  override = undefined;
  up = stubFetch((url) => (url.startsWith(HOST) ? (override ?? { body: fx.hamqth() }) : undefined));
  _resetMemory();
  await clearCaches(["/v1/dx"]);
  vi.useFakeTimers({ toFake: ["Date"] });
  vi.setSystemTime(new Date(SPOTS_NOW_MS));
});
afterEach(() => {
  vi.unstubAllGlobals();
  vi.useRealTimers();
});

const dxCalls = () => up.calls.filter((c) => c.url.startsWith(HOST)).length;
const calls = (b: any) => b.spots.map((s: any) => s.call);
const spot = (over: Record<string, unknown>) => ({ ...fx.hamqth().spots[0], ...over });

describe("mapDx (HamQTH v2 spots, 2026-12-13 capture)", () => {
  it("maps fields; HF + 6 m only (5 VHF spots in the 60-spot capture are dropped); newest first", () => {
    const { spots } = mapDx(fx.hamqth(), NOW_S);
    expect(spots).toHaveLength(55);
    expect(spots.map((s) => s.time)).toEqual([...spots.map((s) => s.time)].sort((a, b) => b - a));
    expect(spots[0]).toEqual({
      call: "CX1RK", // three spots share 22:59:00; ties sort by callsign
      freqKhz: 28515,
      band: "10M",
      mode: "SSB",
      spotter: "K2DRH",
      time: Date.UTC(2026, 11, 13, 22, 59) / 1000,
      comment: "",
      dxcc: 144,
      country: "Uruguay",
      cont: "SA",
    });
    expect(spots.find((s) => s.call === "SV9MBH")).toMatchObject({ freqKhz: 3515, band: "80M", mode: "CW", spotter: "SA7SVR", comment: "CW QRV HELLAS Zone Net", dxcc: 40, country: "Crete", cont: "EU" });
    expect(spots.find((s) => s.call === "S57TW")).toMatchObject({ band: "6M", freqKhz: 50280, mode: "DIGI" });
    expect(spots.find((s) => s.call === "HS0ZEE")).toMatchObject({ band: "160M" });
    expect(spots.some((s) => s.call === "EA3EA")).toBe(false); // 144 MHz
  });

  it("trims, upper-cases, caps comment at 40, null mode -> empty string", () => {
    const raw = fx.hamqth();
    raw.spots[0] = spot({ comment: ` ${"y".repeat(50)} `, mode: null, dxcall: " sv9mbh ", country: "  Crete " });
    const s = mapDx(raw, NOW_S).spots.find((x) => x.call === "SV9MBH")!;
    expect(s.comment).toBe("y".repeat(40));
    expect(s.mode).toBe("");
    expect(s.country).toBe("Crete");
  });

  it("drops spots older than 30 min and malformed records", () => {
    const raw = fx.hamqth();
    raw.spots = [
      spot({ dxcall: "OLD1", time: "2026-12-13T22:29:00Z" }),
      spot({ dxcall: "EDGE", time: "2026-12-13T22:30:00Z" }),
      spot({ dxcall: "NOTIME", time: null }),
      spot({ dxcall: "NOFREQ", freq: null }),
      spot({ dxcall: "" }),
      null,
      "x",
    ];
    expect(mapDx(raw, NOW_S).spots.map((s) => s.call)).toEqual(["EDGE"]);
  });

  it("band comes from the frequency, falling back to HamQTH's band when odd; non-HF dropped", () => {
    const raw = fx.hamqth();
    raw.spots = [spot({ dxcall: "A1", freq: 14025.3, band: "20M" }), spot({ dxcall: "A2", freq: 5405, band: "60M" }), spot({ dxcall: "A3", freq: 144300, band: "2M" }), spot({ dxcall: "A4", freq: 7400, band: "40M" })];
    const m = mapDx(raw, NOW_S).spots;
    expect(m.map((s) => [s.call, s.band])).toEqual([
      ["A1", "20M"],
      ["A2", "60M"],
      ["A4", "40M"],
    ]);
  });

  it("empty spots list is valid; wrong shape throws", () => {
    expect(mapDx({ spots: [] }, NOW_S)).toEqual({ spots: [] });
    expect(() => mapDx({ title: "Validation Failed", status: 422 }, NOW_S)).toThrow();
    expect(() => mapDx([], NOW_S)).toThrow();
    expect(() => mapDx(null, NOW_S)).toThrow();
  });

  it("callWatched matches portable forms", () => {
    const w = new Set(["OK2CQR"]);
    expect(callWatched("OK2CQR", w)).toBe(true);
    expect(callWatched("OK2CQR/P", w)).toBe(true);
    expect(callWatched("DL/OK2CQR", w)).toBe(true);
    expect(callWatched("OK2CQRX", w)).toBe(false);
    expect(callWatched("DL/P", new Set(["P"]))).toBe(false); // short portable suffix is not a callsign
  });
});

describe("GET /v1/dx", () => {
  it("envelope, poll 60, small, newest 20; calls HamQTH once with HF bands and limit=200", async () => {
    const res = await get("/v1/dx");
    const b = await expectEnvelope(res, 200, MAX);
    expect(b).toMatchObject({ v: 1, ts: NOW_S, poll: 60, stale: false });
    expect(res.headers.get("x-relay-cache")).toBe("miss");
    expect(b.spots).toHaveLength(20);
    expect(b.spots[0].call).toBe("CX1RK");
    expect(Object.keys(b)).toEqual(["v", "ts", "poll", "stale", "spots"]);
    expect(b.spots.some((s: any) => "watch" in s)).toBe(false);
    expect(up.calls).toHaveLength(1);
    expect(up.calls[0].url).toBe(DX_URL);
    expect(up.calls[0].url).toContain("limit=200");
    expect(up.calls[0].headers.get("user-agent")).toBe(USER_AGENT);
  });

  it("bands filter (meters or 20M style)", async () => {
    const b = await expectEnvelope(await get("/v1/dx?bands=80,160m,6"), 200, MAX);
    expect(calls(b)).toEqual(expect.arrayContaining(["HS0ZEE", "S57TW", "SV9MBH"]));
    expect(b.spots.every((s: any) => ["80M", "160M", "6M"].includes(s.band))).toBe(true);
    expect(b.spots.length).toBe(4); // 2 x 80M + HS0ZEE (160M) + S57TW (6M)
  });

  it("modes filter: CW, SSB group, DATA (DIGI)", async () => {
    const cw = await expectEnvelope(await get("/v1/dx?modes=CW"), 200, MAX);
    expect(cw.spots.every((s: any) => s.mode === "CW")).toBe(true);
    const ssb = await expectEnvelope(await get("/v1/dx?modes=ssb"), 200, MAX);
    expect(ssb.spots.every((s: any) => s.mode === "SSB")).toBe(true);
    const data = await expectEnvelope(await get("/v1/dx?modes=DATA"), 200, MAX);
    expect(calls(data).sort()).toEqual(["HS0ZEE", "LS2D", "S57TW", "TL8GD"]);
    expect((await expectEnvelope(await get("/v1/dx?modes=FT8,DIGI"), 200, MAX)).spots).toEqual(data.spots);
  });

  it("an unknown mode passes any mode filter (HamQTH semantics)", async () => {
    const raw = fx.hamqth();
    raw.spots = [spot({ dxcall: "NOMODE", mode: null }), spot({ dxcall: "ISCW", mode: "CW" })];
    override = { body: raw };
    const b = await expectEnvelope(await get("/v1/dx?modes=SSB"), 200, MAX);
    expect(calls(b)).toEqual(["NOMODE"]);
  });

  it("dxcc= and calls= only set watch:true; they never filter", async () => {
    const plain = await expectEnvelope(await get("/v1/dx"), 200, MAX);
    const w = await expectEnvelope(await get("/v1/dx?dxcc=40,144&calls=zl4tt,PY3EK"), 200, MAX);
    expect(w.spots.length).toBe(plain.spots.length);
    // watched spots are ranked first (cap-proof), the rest keep newest-first order
    const watchedN = w.spots.filter((s: any) => s.watch).length;
    expect(w.spots.slice(0, watchedN).every((s: any) => s.watch)).toBe(true);
    expect(w.spots.slice(watchedN).map((s: any) => s.call)).toEqual(plain.spots.map((s: any) => s.call).filter((c: string) => !w.spots.some((x: any) => x.watch && x.call === c)).slice(0, 20 - watchedN));
    const flagged = w.spots.filter((s: any) => s.watch === true).map((s: any) => s.call);
    expect(flagged).toEqual(expect.arrayContaining(["SV9MBH", "CX1RK", "ZL4TT", "PY3EK"]));
    for (const s of w.spots) {
      const expected = [40, 144].includes(s.dxcc) || ["ZL4TT", "PY3EK"].includes(s.call);
      expect("watch" in s).toBe(expected);
    }
  });

  it("pfx= flags spots whose DX part starts with a watched prefix (the board's DXCC watch); never filters", async () => {
    const plain = await expectEnvelope(await get("/v1/dx"), 200, MAX);
    const w = await expectEnvelope(await get("/v1/dx?pfx=cx,SV9"), 200, MAX);
    expect(w.spots.length).toBe(plain.spots.length);
    for (const s of w.spots) expect("watch" in s).toBe(/^(CX|SV9)/.test(s.call));
    expect(w.spots.filter((s: any) => s.watch).map((s: any) => s.call)).toEqual(expect.arrayContaining(["CX1RK", "SV9MBH"]));
  });

  it("pfx= ranks a watched prefix first and survives the cap; compound calls use their DX part", async () => {
    const t = (i: number) => new Date(SPOTS_NOW_MS - (i + 1) * 60_000).toISOString().replace(".000", "");
    const raw = { spots: Array.from({ length: 30 }, (_, i) => spot({ dxcall: i === 26 ? "VP8/G4ABC" : i === 27 ? "VP8PJ/P" : `K${i}AB`, time: t(i) })) };
    override = { body: raw };
    const b = await expectEnvelope(await get("/v1/dx?pfx=VP8"), 200, MAX);
    expect(b.spots).toHaveLength(20);
    expect(calls(b).slice(0, 3)).toEqual(["VP8/G4ABC", "VP8PJ/P", "K0AB"]);
    const g = await expectEnvelope(await get("/v1/dx?pfx=G"), 200, MAX);
    expect(g.spots.some((s: any) => s.watch)).toBe(false);   // VP8/G4ABC is in the Falklands, not England
  });

  it("dxPart and prefixWatched", () => {
    expect(dxPart("PJ4/K1ABC")).toBe("PJ4");
    expect(dxPart("K1ABC/P")).toBe("K1ABC");
    expect(dxPart("VP2V/W2MXL")).toBe("VP2V");
    expect(dxPart("ja1xyz")).toBe("JA1XYZ");
    expect(prefixWatched("JA1XYZ", new Set(["JA"]))).toBe(true);
    expect(prefixWatched("JH1XYZ", new Set(["JA"]))).toBe(false);
    expect(prefixWatched("W2MXL/VP9", new Set(["VP9"]))).toBe(false);
    expect(prefixWatched("JA1XYZ", new Set())).toBe(false);
  });

  it("watch flags combine with filters and are applied per request", async () => {
    const b = await expectEnvelope(await get("/v1/dx?bands=10&modes=CW&dxcc=170"), 200, MAX);
    expect(b.spots.every((s: any) => s.band === "10M" && s.mode === "CW")).toBe(true);
    expect(b.spots.filter((s: any) => s.watch).map((s: any) => s.call)).toEqual(["ZL4TT"]);
    const other = await expectEnvelope(await get("/v1/dx?bands=10&modes=CW"), 200, MAX);
    expect(other.spots.some((s: any) => s.watch)).toBe(false);
  });

  it("a watched spot that would be #25 by time is ranked first and survives the cap", async () => {
    const t = (i: number) => new Date(SPOTS_NOW_MS - (i + 1) * 60_000).toISOString().replace(".000", "");
    const raw = { spots: Array.from({ length: 30 }, (_, i) => spot({ dxcall: `K${i}AB`, dxcc: 100 + i, time: t(i) })) };
    override = { body: raw };
    const byCall = await expectEnvelope(await get("/v1/dx?calls=K24AB"), 200, MAX);
    expect(byCall.spots).toHaveLength(20);
    expect(byCall.spots[0]).toMatchObject({ call: "K24AB", watch: true });
    expect(calls(byCall).slice(1, 3)).toEqual(["K0AB", "K1AB"]);
    const byDxcc = await expectEnvelope(await get("/v1/dx?dxcc=129,125"), 200, MAX);
    expect(calls(byDxcc).slice(0, 3)).toEqual(["K25AB", "K29AB", "K0AB"]);
    expect(byDxcc.spots).toHaveLength(20);
    expect(dxCalls()).toBe(1);
  });

  it("serve-time age: a spot ages out of an already-cached body", async () => {
    override = { body: { spots: [spot({ dxcall: "AGING", time: "2026-12-13T22:30:30Z" })] } };
    expect((await expectEnvelope(await get("/v1/dx"), 200, MAX)).spots).toHaveLength(1);
    vi.setSystemTime(new Date(SPOTS_NOW_MS + 59_000));
    const res = await get("/v1/dx");
    expect(res.headers.get("x-relay-cache")).toBe("memory");
    expect((await expectEnvelope(res, 200, MAX)).spots).toEqual([]);
    expect(dxCalls()).toBe(1);
  });

  it("query params never cause extra upstream fetches", async () => {
    await get("/v1/dx");
    await get("/v1/dx?bands=20,40&modes=CW");
    await get("/v1/dx?dxcc=291&calls=K1ABC");
    _resetMemory(); // Cache API layer
    await get("/v1/dx?modes=SSB");
    expect(dxCalls()).toBe(1);
  });

  it("concurrent differently-filtered requests share one upstream fetch", async () => {
    const rs = await Promise.all([get("/v1/dx"), get("/v1/dx?bands=10"), get("/v1/dx?dxcc=40")]);
    for (const r of rs) await expectEnvelope(r, 200, MAX);
    expect(dxCalls()).toBe(1);
  });

  it("TTL: a request inside 60 s is cached (>= 15 s HamQTH minimum); after 60 s it refetches", async () => {
    await get("/v1/dx");
    vi.setSystemTime(new Date(SPOTS_NOW_MS + 30_000));
    const res = await get("/v1/dx");
    expect(res.headers.get("x-relay-cache")).toBe("memory");
    expect((await expectEnvelope(res, 200, MAX)).poll).toBe(60);
    expect(dxCalls()).toBe(1);
    vi.setSystemTime(new Date(SPOTS_NOW_MS + 61_000));
    _expireMemoryFresh();
    await get("/v1/dx");
    expect(dxCalls()).toBe(2);
  });

  it.each<[string, Reply]>([
    ["HTTP 503", { status: 503, body: { title: "Service Unavailable" } }],
    ["HTTP 422", { status: 422, body: { title: "Validation Failed" } }],
    ["network error", "neterr"],
    ["malformed body", { body: "<html>oops" }],
    ["wrong shape", { body: { title: "Validation Failed", status: 422 } }],
  ])("upstream %s after a good fetch -> last good, stale:true, original ts", async (_n, reply) => {
    const good = await expectEnvelope(await get("/v1/dx"), 200, MAX);
    override = reply;
    _expireMemoryFresh();
    vi.setSystemTime(new Date(SPOTS_NOW_MS + 61_000));
    const res = await get("/v1/dx?modes=CW&dxcc=40");
    const stale = await expectEnvelope(res, 200, MAX);
    expect(res.headers.get("x-relay-cache")).toBe("stale");
    expect(stale).toMatchObject({ stale: true, ts: good.ts, poll: 60 });
    expect(stale.spots.length).toBeGreaterThan(0);
    expect(stale.spots.every((s: any) => s.mode === "CW")).toBe(true);
    expect(stale.spots.find((s: any) => s.call === "SV9MBH").watch).toBe(true);
    const n = dxCalls();
    vi.setSystemTime(new Date(SPOTS_NOW_MS + (61 + STALE_HOLD_S - 5) * 1000));
    await get("/v1/dx");
    expect(dxCalls()).toBe(n);
    // no other fallback source: only HamQTH was ever contacted
    expect(up.calls.every((c) => c.url.startsWith(HOST))).toBe(true);
  });

  it("upstream failure with nothing cached -> 503 envelope", async () => {
    override = { status: 500, body: "boom" };
    const b = await expectEnvelope(await get("/v1/dx"), 503);
    expect(b).toMatchObject({ v: 1, poll: 60, stale: true });
    expect(b.error).toBeTruthy();
  });

  it.each(["bands=2", "bands=x", "modes=a,b!", "dxcc=abc", "dxcc=12345", "calls=%20%20,a!b", "pfx=TOOLONG", "pfx=J-A"])("bad query %s -> 400, no upstream call", async (q) => {
    const b = await expectEnvelope(await get(`/v1/dx?${q}`), 400);
    expect(b.error).toBeTruthy();
    expect(dxCalls()).toBe(0);
  });
});
