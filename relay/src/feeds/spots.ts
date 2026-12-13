/** Shared by /v1/pota and /v1/dx: band table, mode groups, query-param parsing, serve-time filtering. */

/** Spots older than this are dropped (at build and again at serve time). */
export const MAX_SPOT_AGE_S = 30 * 60;
/** Spots returned per response. */
export const MAX_SPOTS = 20;
/** Spots kept in the shared cached body (so the per-request filters have something to choose from). */
export const BASE_CAP = 100;
export const MAX_COMMENT = 40;
const MAX_LIST = 30;

/** [band, low kHz, high kHz]; edges are generous (all regions, odd operating practice). */
const BAND_TABLE: [string, number, number][] = [
  ["160M", 1800, 2000],
  ["80M", 3500, 4000],
  ["60M", 5250, 5450],
  ["40M", 7000, 7300],
  ["30M", 10100, 10150],
  ["20M", 14000, 14350],
  ["17M", 18068, 18168],
  ["15M", 21000, 21450],
  ["12M", 24890, 24990],
  ["10M", 28000, 29700],
  ["6M", 50000, 54000],
];
export const HF_BANDS = new Set(BAND_TABLE.map((b) => b[0]));

/** kHz -> "20M" (160M..10M plus 6M), or null outside those bands. */
export function bandOf(freqKhz: number): string | null {
  for (const [name, lo, hi] of BAND_TABLE) if (freqKhz >= lo && freqKhz <= hi) return name;
  return null;
}

const SSB_MODES = ["SSB", "USB", "LSB", "PHONE"];
const DATA_MODES = ["DATA", "DIGI", "FT8", "FT4", "RTTY", "PSK", "PSK31", "PSK63", "JT65", "JT9", "MSK144"];

/** Does `mode` satisfy any filter token? SSB covers SSB/USB/LSB/PHONE; DATA (alias DIGI) covers the digital modes. An unknown (empty) mode passes. */
export function modeMatches(mode: string, tokens: Set<string>): boolean {
  if (mode === "" || tokens.has(mode)) return true;
  if (SSB_MODES.includes(mode) && SSB_MODES.some((m) => tokens.has(m))) return true;
  if (DATA_MODES.includes(mode) && (tokens.has("DATA") || tokens.has("DIGI"))) return true;
  return false;
}

/** Comma list from one query param: trimmed, upper-cased, empties removed, at most 30. Absent -> []. */
export function listParam(sp: URLSearchParams, name: string): string[] {
  const raw = sp.get(name);
  if (!raw) return [];
  return raw
    .split(",")
    .map((s) => s.trim().toUpperCase())
    .filter(Boolean)
    .slice(0, MAX_LIST);
}

export interface SpotQuery {
  bands: Set<string>;
  modes: Set<string>;
  /** POTA only: include RBN-sourced spots (default true). */
  rbn: boolean;
  /** DX only: watch lists (flag only, never filter). */
  dxcc: Set<number>;
  calls: Set<string>;
  /** DX only: call prefixes ("JA", "VP8"), matched against the spot call's DX part (dxPart); flag only. */
  pfx: Set<string>;
}

/** Parse the optional filters. Returns an error string for a bad value (-> HTTP 400). */
export function parseSpotQuery(sp: URLSearchParams): SpotQuery | { error: string } {
  const bands = new Set<string>();
  for (const b of listParam(sp, "bands")) {
    const m = /^(\d{1,3})M?$/.exec(b);
    const name = m ? `${Number(m[1])}M` : "";
    if (!HF_BANDS.has(name)) return { error: `bands: unsupported band "${b}" (use meters, e.g. bands=20,40)` };
    bands.add(name);
  }
  const modes = new Set<string>();
  for (const m of listParam(sp, "modes")) {
    if (!/^[A-Z0-9]{1,8}$/.test(m)) return { error: `modes: bad value "${m}"` };
    modes.add(m);
  }
  const rbnRaw = sp.get("rbn");
  if (rbnRaw !== null && rbnRaw !== "0" && rbnRaw !== "1") return { error: "rbn must be 0 or 1" };
  const dxcc = new Set<number>();
  for (const d of listParam(sp, "dxcc")) {
    if (!/^\d{1,4}$/.test(d)) return { error: `dxcc: bad number "${d}"` };
    dxcc.add(Number(d));
  }
  const calls = new Set<string>();
  for (const c of listParam(sp, "calls")) {
    if (!/^[A-Z0-9/-]{2,14}$/.test(c)) return { error: `calls: bad callsign "${c}"` };
    calls.add(c);
  }
  const pfx = new Set<string>();
  for (const p of listParam(sp, "pfx")) {
    if (!/^[A-Z0-9]{1,5}$/.test(p)) return { error: `pfx: bad prefix "${p}"` };
    pfx.add(p);
  }
  return { bands, modes, rbn: rbnRaw !== "0", dxcc, calls, pfx };
}

/** Does `call` match a watched callsign, including portable forms (DL/OK2CQR, OK2CQR/P)? */
export function callWatched(call: string, calls: Set<string>): boolean {
  if (calls.has(call)) return true;
  return call.split("/").some((part) => part.length >= 3 && calls.has(part));
}

/**
 * The part of a call that says where the station is (the board's dxccPart, firmware core/wsjtx): "PJ4/K1ABC" -> "PJ4",
 * "K1ABC/P" -> "K1ABC", "VP2V/W2MXL" -> "VP2V", "JA1XYZ" -> "JA1XYZ".
 */
export function dxPart(call: string): string {
  const c = call.toUpperCase();
  const base = baseCall(c);
  const slash = c.indexOf("/");
  return slash > 0 && !c.startsWith(base) ? c.slice(0, slash) : base;
}

/** Does the spot's DX part start with one of the watched prefixes? */
export function prefixWatched(call: string, pfx: Set<string>): boolean {
  if (pfx.size === 0) return false;
  const part = dxPart(call);
  for (const p of pfx) if (part.startsWith(p)) return true;
  return false;
}

const NOT_A_CALL = new Set(["P", "M", "MM", "AM", "QRP", "QRPP", "A", "B", "LH", "T"]);
/** Base callsign without portable/mobile/QRP-style affixes: "DL/OK2CQR/P" -> "OK2CQR". */
export function baseCall(call: string): string {
  const parts = call.toUpperCase().split("/").filter((p) => p && !NOT_A_CALL.has(p) && !/^\d$/.test(p));
  return parts.sort((a, b) => b.length - a.length)[0] ?? call.toUpperCase();
}

/** Newest first, but watched spots (watch:true) ahead of the rest; each group keeps its order. */
export function watchedFirst<T extends object>(spots: T[]): T[] {
  return [...spots.filter((s) => "watch" in s), ...spots.filter((s) => !("watch" in s))];
}

export const clip = (x: unknown, max: number): string => (typeof x === "string" ? x.trim().slice(0, max).trimEnd() : "");

/**
 * Apply a serve-time transform to the JSON body of a 2xx feed response (headers, envelope and status kept).
 * Error responses pass through untouched. The filters run here, after serveFeed, so every query shape
 * shares one cached upstream fetch.
 */
export async function transformBody(res: Response, fn: (body: Record<string, unknown>) => void): Promise<Response> {
  if (res.status !== 200) return res;
  const body = (await res.json()) as Record<string, unknown>;
  fn(body);
  return new Response(JSON.stringify(body), { status: res.status, headers: res.headers });
}
