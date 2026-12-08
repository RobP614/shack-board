/** /v1/alerts: NWS active alerts for a point -> up to 3, most severe first. */
import { UpstreamError, fetchText, isObj, isoToEpoch } from "../http";
import type { LatLon } from "../geo";

export const ALERTS_TTL_S = 180;
export const MAX_ALERTS = 3;
const MAX_EVENT_LEN = 40;

export function alertsUrl(q: LatLon): string {
  return `https://api.weather.gov/alerts/active?point=${q.lat},${q.lon}&status=actual&message_type=alert,update`;
}

const SEV = ["Extreme", "Severe", "Moderate", "Minor"] as const;
type Sev = (typeof SEV)[number];
const URG = ["Immediate", "Expected", "Future", "Past", "Unknown"];

export interface Alert {
  event: string;
  sev: Sev;
  urg: string;
  onset: number;
  ends: number;
}

/** Pure mapping. nowS drops alerts that have already ended. */
export function mapAlerts(raw: unknown, nowS: number): { alerts: Alert[] } {
  if (!isObj(raw) || !Array.isArray(raw.features)) throw new UpstreamError("nws: unexpected shape");
  const out: Alert[] = [];
  for (const f of raw.features) {
    const p = isObj(f) && isObj(f.properties) ? f.properties : null;
    if (!p || typeof p.event !== "string" || !p.event.trim()) continue;
    if (p.status !== undefined && p.status !== "Actual") continue;
    if (p.messageType === "Cancel") continue;
    const ends = isoToEpoch(p.ends);
    if (ends && ends <= nowS) continue;
    const expires = isoToEpoch(p.expires);
    if (expires && expires <= nowS) continue;
    const sev: Sev = (SEV as readonly string[]).includes(p.severity as string) ? (p.severity as Sev) : "Minor"; // Unknown -> Minor
    out.push({
      event: p.event.trim().toUpperCase().slice(0, MAX_EVENT_LEN),
      sev,
      urg: URG.includes(p.urgency as string) ? (p.urgency as string) : "Unknown",
      onset: isoToEpoch(p.onset) || isoToEpoch(p.effective),
      ends,
    });
  }
  out.sort((a, b) => SEV.indexOf(a.sev) - SEV.indexOf(b.sev) || URG.indexOf(a.urg) - URG.indexOf(b.urg) || a.onset - b.onset);
  // Several polygons of the same warning (common for flood warnings) show once: keep the first (most severe) of each event.
  const seen = new Set<string>();
  return { alerts: out.filter((a) => !seen.has(a.event) && seen.add(a.event)).slice(0, MAX_ALERTS) };
}

/** Last-good filter: never serve a warning that has ended since it was cached. */
export function dropEnded(body: Record<string, unknown>, nowMs: number): Record<string, unknown> {
  const nowS = Math.floor(nowMs / 1000);
  const alerts = Array.isArray(body.alerts) ? (body.alerts as Alert[]) : [];
  return { ...body, alerts: alerts.filter((a) => !a.ends || a.ends > nowS) };
}

export async function fetchAlerts(q: LatLon, nowS: number) {
  const r = await fetchText(alertsUrl(q), "application/geo+json");
  // Points outside NWS coverage (outside the US) get 400 "out of bounds": no alerts can exist there.
  if (r.status === 400 && /out of bounds/i.test(r.text)) return { alerts: [] as Alert[] };
  if (r.status < 200 || r.status > 299) throw new UpstreamError(`api.weather.gov: HTTP ${r.status}`);
  let raw: unknown;
  try {
    raw = JSON.parse(r.text);
  } catch {
    throw new UpstreamError("api.weather.gov: bad JSON");
  }
  return mapAlerts(raw, nowS);
}
