/** /v1/dx: HamQTH v2 DX cluster spots (HF + 6 m) -> newest 20, optional filters, watch flags. Data provided by HamQTH.com. */
import { UpstreamError, fetchJson, isObj, isoToEpoch, numOrNull } from "../http";
import { BASE_CAP, HF_BANDS, MAX_COMMENT, MAX_SPOTS, MAX_SPOT_AGE_S, bandOf, callWatched, clip, prefixWatched, modeMatches, watchedFirst, type SpotQuery } from "./spots";

/** HamQTH asks for no more than one request per 15 s; one per minute for the whole relay. */
export const DX_TTL_S = 60;
/** HF + 6 m only, newest 200 (the maximum), so VHF/UHF chatter never crowds out HF. */
export const DX_URL = "https://www.hamqth.com/api/v2/spots?bands=160M,80M,60M,40M,30M,20M,17M,15M,12M,10M,6M&limit=200";

export interface DxSpot {
  call: string;
  freqKhz: number;
  band: string;
  mode: string;
  spotter: string;
  time: number;
  comment: string;
  dxcc: number;
  country: string;
  cont: string;
  /** Only present (true) on /v1/dx responses, set per request from `dxcc=` / `calls=`. */
  watch?: true;
}

/** Pure mapping: newest first, non-HF and older-than-30-min spots dropped, capped at BASE_CAP. */
export function mapDx(raw: unknown, nowS: number): { spots: DxSpot[] } {
  if (!isObj(raw) || !Array.isArray(raw.spots)) throw new UpstreamError("hamqth: unexpected shape");
  const spots: DxSpot[] = [];
  for (const r of raw.spots) {
    if (!isObj(r)) continue;
    const call = clip(r.dxcall, 14).toUpperCase();
    const freqKhz = numOrNull(r.freq);
    const time = isoToEpoch(r.time);
    if (!call || freqKhz === null || !time || time < nowS - MAX_SPOT_AGE_S) continue;
    const upBand = clip(r.band, 6).toUpperCase();
    const band = bandOf(freqKhz) ?? (HF_BANDS.has(upBand) ? upBand : null);
    if (!band) continue; // VHF and up, or not a ham band
    spots.push({
      call,
      freqKhz,
      band,
      mode: clip(r.mode, 8).toUpperCase(), // CW | SSB | DIGI, "" when unknown
      spotter: clip(r.spotter, 14).toUpperCase(),
      time,
      comment: clip(r.comment, MAX_COMMENT),
      dxcc: numOrNull(r.dxcc) ?? 0,
      country: clip(r.country, 24),
      cont: clip(r.continent, 2).toUpperCase(),
    });
  }
  spots.sort((a, b) => b.time - a.time || a.call.localeCompare(b.call));
  return { spots: spots.slice(0, BASE_CAP) };
}

/** Serve-time filter (age, bands, modes), watch flags (flag only, never a filter), watched first, then newest, cap 20. */
export function filterDx(spots: DxSpot[], q: SpotQuery, nowS: number): DxSpot[] {
  const flagged = spots
    .filter((s) => s.time >= nowS - MAX_SPOT_AGE_S)
    .filter((s) => q.bands.size === 0 || q.bands.has(s.band))
    .filter((s) => q.modes.size === 0 || modeMatches(s.mode, q.modes))
    .map((s) => {
      const { watch: _w, ...rest } = s;
      return q.dxcc.has(s.dxcc) || callWatched(s.call, q.calls) || prefixWatched(s.call, q.pfx) ? { ...rest, watch: true as const } : rest;
    });
  return watchedFirst(flagged).slice(0, MAX_SPOTS); // watched spots are never cut by the cap
}

export async function fetchDx(nowS: number) {
  return mapDx(await fetchJson(DX_URL), nowS);
}
