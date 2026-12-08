/** Query validation: lat/lon rounded to 2 decimals (about 1 km) for cache hits and privacy. */

const NUM_RE = /^-?\d{1,3}(\.\d+)?$/;

/** "40.7128" -> "40.71"; null when not a plain decimal within +-max. "-0.00" becomes "0.00". */
export function roundCoord(raw: string | null, max: number): string | null {
  if (raw === null) return null;
  const s = raw.trim();
  if (!NUM_RE.test(s)) return null;
  const n = Number(s);
  if (!Number.isFinite(n) || Math.abs(n) > max) return null;
  const r = (Math.round(n * 100) / 100).toFixed(2);
  return r === "-0.00" ? "0.00" : r;
}

export type LatLon = { lat: string; lon: string };

/** Both coordinates, or an error message for a 400. */
export function parseLatLon(sp: URLSearchParams): LatLon | { error: string } {
  const lat = roundCoord(sp.get("lat"), 90);
  const lon = roundCoord(sp.get("lon"), 180);
  if (lat === null || lon === null) return { error: "lat and lon required: decimal degrees, lat -90..90, lon -180..180" };
  return { lat, lon };
}
