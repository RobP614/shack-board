/** /v1/wx: Open-Meteo forecast -> current conditions, 3-day forecast, tonight's hourly cloud cover. */
import { UpstreamError, fetchJson, isObj, numOrNull, reqNum } from "../http";
import type { LatLon } from "../geo";

export const WX_TTL_S = 600;
export type Units = "us" | "si";

const CURRENT = "temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,wind_gusts_10m,wind_direction_10m,weather_code,is_day";
const DAILY = "weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max";

/** past_days=1 so a pre-dawn request still has last evening's hours; forecast_days=3 = today + 2. Times are local (timezone=auto). */
export function wxUrl(q: LatLon, units: Units): string {
  const p = new URLSearchParams({
    latitude: q.lat,
    longitude: q.lon,
    current: CURRENT,
    hourly: "cloud_cover",
    daily: DAILY,
    timezone: "auto",
    past_days: "1",
    forecast_days: "3",
    temperature_unit: units === "us" ? "fahrenheit" : "celsius",
    wind_speed_unit: units === "us" ? "mph" : "kmh",
  });
  return `https://api.open-meteo.com/v1/forecast?${p}`;
}

const DIRS = ["N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"];
const DOW = ["SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"];
/** First night hour and how many hourly values: 18:00 through 06:00 local inclusive. */
export const NIGHT_START_HOUR = 18;
export const NIGHT_HOURS = 13;

export function compass(deg: number): string {
  return DIRS[Math.round((((deg % 360) + 360) % 360) / 22.5) % 16];
}

function ymd(s: string): [number, number, number] | null {
  const m = /^(\d{4})-(\d{2})-(\d{2})/.exec(s);
  return m ? [Number(m[1]), Number(m[2]), Number(m[3])] : null;
}

function dowOf(date: string): string {
  const d = ymd(date);
  if (!d) throw new UpstreamError("open-meteo: bad daily date");
  return DOW[new Date(Date.UTC(d[0], d[1] - 1, d[2])).getUTCDay()];
}

function prevDate(date: string): string {
  const d = ymd(date)!;
  return new Date(Date.UTC(d[0], d[1] - 1, d[2] - 1)).toISOString().slice(0, 10);
}

const int = (n: number) => Math.round(n) + 0; // + 0 turns -0 into 0

function arr(x: unknown, what: string): unknown[] {
  if (!Array.isArray(x)) throw new UpstreamError(`open-meteo: missing ${what}`);
  return x;
}

/** Pure mapping. Throws UpstreamError when a required field is missing; optional ones degrade. */
export function mapWx(raw: unknown) {
  if (!isObj(raw) || !isObj(raw.current) || !isObj(raw.daily)) throw new UpstreamError("open-meteo: unexpected shape");
  const c = raw.current;
  const curTime = typeof c.time === "string" ? c.time : "";
  if (!ymd(curTime)) throw new UpstreamError("open-meteo: missing current.time");
  const today = curTime.slice(0, 10);

  const t = reqNum(c.temperature_2m, "current temperature");
  const wind = numOrNull(c.wind_speed_10m) ?? 0;
  const dirDeg = numOrNull(c.wind_direction_10m);
  const cur = {
    t: int(t),
    feels: int(numOrNull(c.apparent_temperature) ?? t),
    rh: int(numOrNull(c.relative_humidity_2m) ?? 0),
    wind: int(wind),
    gust: int(Math.max(numOrNull(c.wind_gusts_10m) ?? wind, wind)),
    dir: dirDeg === null ? "" : compass(dirDeg),
    code: int(reqNum(c.weather_code, "current weather_code")),
    day: numOrNull(c.is_day) === 1,
  };

  const d = raw.daily;
  const dates = arr(d.time, "daily.time");
  const i0 = dates.indexOf(today);
  if (i0 < 0 || dates.length < i0 + 3) throw new UpstreamError("open-meteo: daily does not cover 3 days from today");
  const hi = arr(d.temperature_2m_max, "daily max"), lo = arr(d.temperature_2m_min, "daily min");
  const codes = arr(d.weather_code, "daily weather_code");
  const pops = Array.isArray(d.precipitation_probability_max) ? d.precipitation_probability_max : [];
  const daily = [0, 1, 2].map((k) => {
    const i = i0 + k;
    return {
      dow: dowOf(String(dates[i])),
      hi: int(reqNum(hi[i], "daily max")),
      lo: int(reqNum(lo[i], "daily min")),
      code: int(reqNum(codes[i], "daily weather_code")),
      pop: int(numOrNull(pops[i]) ?? 0),
    };
  });

  // Tonight: 18:00 today .. 06:00 tomorrow; before 06:00 the night in progress (started yesterday).
  const hour = Number(curTime.slice(11, 13));
  const nightDate = hour < 6 ? prevDate(today) : today;
  const cloud: (number | null)[] = [];
  if (isObj(raw.hourly) && Array.isArray(raw.hourly.time) && Array.isArray(raw.hourly.cloud_cover)) {
    const h = raw.hourly;
    const start = (h.time as unknown[]).indexOf(`${nightDate}T${NIGHT_START_HOUR}:00`);
    if (start >= 0) {
      for (let i = start; i < start + NIGHT_HOURS && i < (h.time as unknown[]).length; i++) {
        const v = numOrNull((h.cloud_cover as unknown[])[i]);
        cloud.push(v === null ? null : int(v));
      }
    }
  }
  const known = cloud.filter((v): v is number => v !== null);
  const cloudAvg = known.length ? int(known.reduce((a, b) => a + b, 0) / known.length) : null;

  return { cur, daily, night: { cloud, cloudAvg }, utcOffset: int(numOrNull(raw.utc_offset_seconds) ?? 0) };
}

export async function fetchWx(q: LatLon, units: Units) {
  return mapWx(await fetchJson(wxUrl(q, units)));
}
