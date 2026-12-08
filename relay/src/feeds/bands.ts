/** /v1/bands: HamQSL (N0NBH) solar XML -> SFI, A, K and the HF band day/night ratings. */
import { UpstreamError, fetchOk } from "../http";

export const BANDS_TTL_S = 3600;
export const HAMQSL_URL = "https://www.hamqsl.com/solarxml.php";

const BANDS = ["80-40", "30-20", "17-15", "12-10"] as const;
type Rating = "G" | "F" | "P";
const MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];

function tag(xml: string, name: string): string | null {
  const m = new RegExp(`<${name}>\\s*([^<]*?)\\s*</${name}>`).exec(xml);
  return m ? m[1] : null;
}

function reqInt(xml: string, name: string): number {
  const s = tag(xml, name);
  const n = s !== null && /^\d+(\.\d+)?$/.test(s) ? Math.round(Number(s)) : NaN;
  if (!Number.isFinite(n)) throw new UpstreamError(`hamqsl: missing ${name}`);
  return n;
}

/** " 08 Dec 2026 0315 GMT" -> epoch s; 0 if unparsable. */
export function parseUpdated(s: string | null): number {
  const m = s ? /(\d{1,2})\s+([A-Za-z]{3})\s+(\d{4})\s+(\d{2})(\d{2})\s*GMT/.exec(s) : null;
  if (!m) return 0;
  const mon = MONTHS.indexOf(m[2][0].toUpperCase() + m[2].slice(1).toLowerCase());
  if (mon < 0) return 0;
  return Date.UTC(Number(m[3]), mon, Number(m[1]), Number(m[4]), Number(m[5])) / 1000;
}

function rating(s: string): Rating {
  const t = s.trim().toLowerCase();
  return t === "good" ? "G" : t === "fair" ? "F" : "P"; // Poor, or anything unexpected
}

/** Pure mapping. Throws UpstreamError unless SFI, A, K and all 8 band ratings are present. */
export function mapBands(xml: string) {
  if (typeof xml !== "string" || !xml.includes("<solardata>")) throw new UpstreamError("hamqsl: not solar XML");
  const found: Record<string, Partial<Record<"d" | "n", Rating>>> = {};
  for (const m of xml.matchAll(/<band\s+name="(\d+)m-(\d+)m"\s+time="(day|night)"\s*>\s*([^<]*?)\s*<\/band>/g)) {
    (found[`${m[1]}-${m[2]}`] ??= {})[m[3] === "day" ? "d" : "n"] = rating(m[4]);
  }
  const bands = {} as Record<(typeof BANDS)[number], { d: Rating; n: Rating }>;
  for (const b of BANDS) {
    const f = found[b];
    if (!f?.d || !f?.n) throw new UpstreamError(`hamqsl: missing band ${b}`);
    bands[b] = { d: f.d, n: f.n };
  }
  return {
    sfi: reqInt(xml, "solarflux"),
    a: reqInt(xml, "aindex"),
    k: reqInt(xml, "kindex"),
    updated: parseUpdated(tag(xml, "updated")),
    bands,
  };
}

export async function fetchBands() {
  return mapBands(await fetchOk(HAMQSL_URL, "text/xml, application/xml"));
}
