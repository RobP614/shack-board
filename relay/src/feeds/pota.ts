/** /v1/pota: POTA activator spots (api.pota.app, no auth, no published terms) -> newest 20, optional filters. */
import { UpstreamError, fetchJson, isObj, numOrNull } from "../http";
import { BASE_CAP, MAX_COMMENT, MAX_SPOTS, MAX_SPOT_AGE_S, baseCall, bandOf, clip, modeMatches, watchedFirst, type SpotQuery } from "./spots";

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
  /** Cached body only (removed before serving): further park references of a multi-park activation. */
  more?: string[];
  /** Only on /v1/pota responses, set per request from `calls=`. */
  watch?: true;
}

const QRT = /\bQRT\b/i;
const REF = /\b[A-Z]{1,3}-\d{3,6}\b/g;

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
  const full = new Map<PotaSpot, string>(); // untruncated comment, for the QRT test
  for (const r of raw) {
    if (!isObj(r) || r.invalid) continue;
    const call = clip(r.activator, 14).toUpperCase();
    const ref = clip(r.reference, 12).toUpperCase();
    const freqKhz = numOrNull(r.frequency);
    const time = parsePotaTime(r.spotTime);
    if (!call || !ref || freqKhz === null || freqKhz <= 0 || !time || time < nowS - MAX_SPOT_AGE_S) continue;
    const comment = clip(r.comments, MAX_COMMENT);
    const more = [
      ...new Set([...clip(r.otherReferences, 200).toUpperCase().split(/[\s,;]+/), ...(clip(r.comments, 200).toUpperCase().match(REF) ?? [])].filter((x) => x && x !== ref)),
    ].slice(0, 8);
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
      comment,
      ...(more.length ? { more } : {}),
    });
    full.set(spots[spots.length - 1], clip(r.comments, 200));
  }
  spots.sort((a, b) => b.time - a.time || a.call.localeCompare(b.call));
  // QRT in the newest spot of an activator+park means the activation ended: drop it and anything older for the same pair.
  const ended = new Set<string>();
  const seen = new Set<string>();
  const live = spots.filter((s) => {
    const k = `${baseCall(s.call)}|${s.ref}`;
    if (ended.has(k)) return false;
    const qrt = QRT.test(full.get(s) ?? s.comment);
    if (!seen.has(k)) {
      seen.add(k);
      if (qrt) ended.add(k);
    }
    return !qrt; // an older QRT spot behind a newer live one is history, not worth showing either
  });
  return { spots: live.slice(0, BASE_CAP) };
}

/** Does the spot match a watched callsign (base call) or park reference (the main one or any further one)? */
function potaWatched(s: PotaSpot, calls: Set<string>): boolean {
  if (calls.size === 0) return false;
  const base = baseCall(s.call);
  for (const c of calls) if (c === s.call || baseCall(c) === base || c === s.ref || s.more?.includes(c)) return true;
  return false;
}

/** Serve-time filter: age, rbn, bands (meters, from freq), modes; `calls=` sets watch:true and ranks those first; cap 20. */
export function filterPota(spots: PotaSpot[], q: SpotQuery, nowS: number): PotaSpot[] {
  const flagged = spots
    .filter((s) => s.time >= nowS - MAX_SPOT_AGE_S)
    .filter((s) => q.rbn || s.src.toUpperCase() !== "RBN")
    .filter((s) => q.bands.size === 0 || q.bands.has(bandOf(s.freqKhz) ?? ""))
    .filter((s) => q.modes.size === 0 || modeMatches(s.mode, q.modes))
    .map((s) => {
      const { more: _m, watch: _w, ...rest } = s;
      return potaWatched(s, q.calls) ? { ...rest, watch: true as const } : rest;
    });
  return watchedFirst(flagged).slice(0, MAX_SPOTS); // watched spots are never cut by the cap
}

export async function fetchPota(nowS: number) {
  return mapPota(await fetchJson(POTA_URL), nowS);
}
