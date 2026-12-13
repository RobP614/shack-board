/** /v1/pota: POTA activator spots (api.pota.app, no auth, no published terms) -> newest 20, optional filters. */
import { UpstreamError, fetchJson, isObj, numOrNull } from "../http";
import { BASE_CAP, MAX_COMMENT, MAX_SPOTS, MAX_SPOT_AGE_S, bandOf, clip, modeMatches, type SpotQuery } from "./spots";

/** One upstream fetch per minute for the whole relay, whatever the query strings. */
export const POTA_TTL_S = 60;
export const POTA_URL = "https://api.pota.app/spot/activator";

export interface PotaSpot {
  call: string;
  ref: string;
  park: string;
  loc: string;
  st: string;
  freqKhz: number;
  mode: string;
  time: number;
  src: string;
  comment: string;
}

/**
 * spotTime is "2026-12-13T22:54:28": no zone designator. Compared with the capture time (HTTP Date
 * header) the newest spots are seconds old only when read as UTC, so it is treated as UTC (assumption,
 * see FIELD_NOTES).
 */
export function parsePotaTime(x: unknown): number {
  if (typeof x !== "string") return 0;
  const iso = /(Z|[+-]\d{2}:?\d{2})$/.test(x) ? x : `${x}Z`;
  const ms = Date.parse(iso);
  return Number.isFinite(ms) ? Math.floor(ms / 1000) : 0;
}

/** "US-MS" -> "MS" for US and CA only; multi-park spots ("US-ID,US-UT") use the first. Else "". */
export function stateOf(loc: string): string {
  const m = /^(US|CA)-([A-Z]{2})\b/.exec(loc.trim().toUpperCase());
  return m ? m[2] : "";
}

/** Pure mapping of the whole upstream array: newest first, older than 30 min and invalid spots dropped, capped at BASE_CAP. */
export function mapPota(raw: unknown, nowS: number): { spots: PotaSpot[] } {
  if (!Array.isArray(raw)) throw new UpstreamError("pota: unexpected shape");
  const spots: PotaSpot[] = [];
  for (const r of raw) {
    if (!isObj(r) || r.invalid) continue;
    const call = clip(r.activator, 14).toUpperCase();
    const ref = clip(r.reference, 12).toUpperCase();
    const freqKhz = numOrNull(r.frequency);
    const time = parsePotaTime(r.spotTime);
    if (!call || !ref || freqKhz === null || freqKhz <= 0 || !time || time < nowS - MAX_SPOT_AGE_S) continue;
    const loc = clip(r.locationDesc, 12).toUpperCase();
    spots.push({
      call,
      ref,
      park: clip(r.parkName, 32) || clip(r.name, 32),
      loc,
      st: stateOf(loc),
      freqKhz,
      mode: clip(r.mode, 8).toUpperCase(),
      time,
      src: clip(r.source, 16),
      comment: clip(r.comments, MAX_COMMENT),
    });
  }
  spots.sort((a, b) => b.time - a.time || a.call.localeCompare(b.call));
  return { spots: spots.slice(0, BASE_CAP) };
}

/** Serve-time filter: age, rbn, bands (meters, from freq), modes; newest 20. */
export function filterPota(spots: PotaSpot[], q: SpotQuery, nowS: number): PotaSpot[] {
  return spots
    .filter((s) => s.time >= nowS - MAX_SPOT_AGE_S)
    .filter((s) => q.rbn || s.src.toUpperCase() !== "RBN")
    .filter((s) => q.bands.size === 0 || q.bands.has(bandOf(s.freqKhz) ?? ""))
    .filter((s) => q.modes.size === 0 || modeMatches(s.mode, q.modes))
    .slice(0, MAX_SPOTS);
}

export async function fetchPota(nowS: number) {
  return mapPota(await fetchJson(POTA_URL), nowS);
}
