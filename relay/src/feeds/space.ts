/** /v1/space: NOAA SWPC JSON -> Kp now / 24 h max, GOES X-ray class now / 6 h max, NOAA G and R scales. */
import { UpstreamError, fetchJson, isObj, numOrNull } from "../http";

export const SPACE_TTL_S = 900;
const SWPC = "https://services.swpc.noaa.gov";
export const SWPC_URLS = {
  /** Required: 3-hour planetary K (about 8 days of bins). */
  kp3h: `${SWPC}/products/noaa-planetary-k-index.json`,
  /** Optional: 1-minute estimated Kp (nowcast; refines `kp`). */
  kp1m: `${SWPC}/json/planetary_k_index_1m.json`,
  /** Required: GOES primary X-ray flux, 1-minute, last 6 h. */
  xray: `${SWPC}/json/goes/primary/xrays-6-hour.json`,
  /** Optional: NOAA scales (G/R); derived from Kp / X-ray when missing. */
  scales: `${SWPC}/products/noaa-scales.json`,
};

export interface SpaceInputs {
  kp3h: unknown;
  kp1m?: unknown;
  xray: unknown;
  scales?: unknown;
}

/**
 * Rows as objects. SWPC "products/" files have been both arrays of objects and (historically) arrays of
 * arrays with a header row; accept either so a format flip does not take the screen down.
 */
function rows(raw: unknown): Record<string, unknown>[] {
  if (!Array.isArray(raw)) return [];
  if (raw.length && Array.isArray(raw[0])) {
    const head = (raw[0] as unknown[]).map(String);
    return raw.slice(1).filter(Array.isArray).map((r) => Object.fromEntries(head.map((h, i) => [h, (r as unknown[])[i]])));
  }
  return raw.filter(isObj);
}

const r1 = (n: number) => Math.round(n * 10) / 10 + 0;

const CLASSES: [string, number][] = [["X", 1e-4], ["M", 1e-5], ["C", 1e-6], ["B", 1e-7], ["A", 1e-8]];
/** W/m^2 (0.1-0.8 nm) -> "C1.4". Truncated, not rounded, so 9.99e-6 is C9.9, never C10.0. */
export function xrayClass(flux: number): string {
  const [letter, base] = CLASSES.find(([, b]) => flux >= b) ?? CLASSES[CLASSES.length - 1];
  return `${letter}${(Math.floor((flux / base) * 10 + 1e-9) / 10).toFixed(1)}`;
}

/** NOAA G scale from Kp: G1 = Kp 5- (4.67) and up ... G5 = Kp 9-. */
export function gFromKp(kp: number): number {
  return Math.min(5, Math.max(0, Math.floor(kp + 0.34) - 4));
}
/** NOAA R scale from peak X-ray flux: R1 M1, R2 M5, R3 X1, R4 X10, R5 X20. */
export function rFromFlux(flux: number): number {
  return flux >= 2e-3 ? 5 : flux >= 1e-3 ? 4 : flux >= 1e-4 ? 3 : flux >= 5e-5 ? 2 : flux >= 1e-5 ? 1 : 0;
}

function scale(scales: unknown, which: "G" | "R"): number | null {
  if (!isObj(scales) || !isObj(scales["0"])) return null;
  const s = (scales["0"] as Record<string, unknown>)[which];
  const n = isObj(s) ? numOrNull(s.Scale) : null;
  return n !== null && Number.isInteger(n) && n >= 0 && n <= 5 ? n : null;
}

/** Pure mapping. Throws UpstreamError when the 3-hour Kp or the X-ray series is unusable. */
export function mapSpace(inp: SpaceInputs) {
  const k3 = rows(inp.kp3h)
    .map((r) => ({ t: Date.parse(String(r.time_tag) + (String(r.time_tag).endsWith("Z") ? "" : "Z")), kp: numOrNull(r.Kp ?? r.kp) }))
    .filter((r): r is { t: number; kp: number } => Number.isFinite(r.t) && r.kp !== null)
    .sort((a, b) => a.t - b.t);
  if (!k3.length) throw new UpstreamError("swpc: no 3-hour Kp");
  const latest3 = k3[k3.length - 1];

  const k1 = rows(inp.kp1m)
    .map((r) => numOrNull(r.estimated_kp ?? r.kp_index))
    .filter((n): n is number => n !== null);
  const kp = k1.length ? k1[k1.length - 1] : latest3.kp;
  // 24 h = the latest 3-hour bin and the 7 before it (bins are labelled by their start time).
  const day = k3.filter((r) => r.t > latest3.t - 24 * 3600 * 1000).map((r) => r.kp);
  const kpMax24 = Math.max(kp, ...day);

  const xr = rows(inp.xray)
    .filter((r) => r.energy === "0.1-0.8nm")
    .map((r) => ({ t: Date.parse(String(r.time_tag)), f: numOrNull(r.flux) }))
    .filter((r): r is { t: number; f: number } => Number.isFinite(r.t) && r.f !== null && r.f > 0)
    .sort((a, b) => a.t - b.t);
  if (!xr.length) throw new UpstreamError("swpc: no X-ray flux");
  const cur = xr[xr.length - 1].f;
  const max = Math.max(...xr.map((r) => r.f));

  return {
    kp: r1(kp),
    kpMax24: r1(kpMax24),
    xray: xrayClass(cur),
    xrayMax6h: xrayClass(max),
    g: scale(inp.scales, "G") ?? gFromKp(kp),
    r: scale(inp.scales, "R") ?? rFromFlux(cur),
  };
}

export async function fetchSpace() {
  const optional = (url: string) => fetchJson(url).catch(() => undefined);
  const [kp3h, xray, kp1m, scales] = await Promise.all([
    fetchJson(SWPC_URLS.kp3h),
    fetchJson(SWPC_URLS.xray),
    optional(SWPC_URLS.kp1m),
    optional(SWPC_URLS.scales),
  ]);
  return mapSpace({ kp3h, kp1m, xray, scales });
}
