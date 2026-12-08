import { describe, expect, it } from "vitest";
import { compass, mapWx, wxUrl } from "../src/feeds/wx";
import { fx } from "./helpers";

describe("mapWx (Open-Meteo, NYC capture 2026-12-07 22:15 local)", () => {
  it("maps current, 3 days from today, tonight's clouds and the UTC offset (us units)", () => {
    expect(mapWx(fx.omUs())).toEqual({
      cur: { t: 42, feels: 34, rh: 57, wind: 8, gust: 24, dir: "WNW", code: 0, day: false },
      daily: [
        { dow: "MON", hi: 66, lo: 40, code: 63, pop: 100 },
        { dow: "TUE", hi: 47, lo: 35, code: 3, pop: 0 },
        { dow: "WED", hi: 48, lo: 35, code: 3, pop: 0 },
      ],
      night: { cloud: [0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0], cloudAvg: 0 },
      utcOffset: -18000,
    });
  });

  it("si units come straight from Open-Meteo (Celsius, km/h)", () => {
    const r = mapWx(fx.omSi());
    expect(r.cur).toMatchObject({ t: 6, feels: 1, wind: 13, gust: 38 });
    expect(r.daily[0]).toMatchObject({ dow: "MON", hi: 19, lo: 4 });
  });

  it("night window: 18:00 today through 06:00 tomorrow, 13 hourly values", () => {
    const raw = fx.omUs();
    const i = raw.hourly.time.indexOf("2026-12-07T18:00");
    raw.hourly.cloud_cover = raw.hourly.cloud_cover.map((_: number, k: number) => k - i); // value = hours after 18:00
    expect(mapWx(raw).night.cloud).toEqual([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]);
  });

  it("before 06:00 local it reports the night in progress (started yesterday 18:00)", () => {
    const raw = fx.omUs();
    raw.current.time = "2026-12-08T03:00";
    raw.daily.time = ["2026-12-07", "2026-12-08", "2026-12-09", "2026-12-10"]; // past_days=1 at 03:00 on Dec 8
    const i = raw.hourly.time.indexOf("2026-12-07T18:00");
    raw.hourly.cloud_cover = raw.hourly.cloud_cover.map((_: number, k: number) => (k - i) * 5);
    const r = mapWx(raw);
    expect(r.night.cloud[0]).toBe(0);
    expect(r.night.cloud).toHaveLength(13);
    expect(r.daily[0].dow).toBe("TUE"); // forecast still starts today (Dec 8)
  });

  it("at 06:00 and in the afternoon it reports tonight", () => {
    const raw = fx.omUs();
    raw.current.time = "2026-12-07T06:00";
    const i = raw.hourly.time.indexOf("2026-12-07T18:00");
    raw.hourly.cloud_cover[i] = 77;
    expect(mapWx(raw).night.cloud[0]).toBe(77);
  });

  it("null cloud values stay null and are left out of the average", () => {
    const raw = fx.omUs();
    const i = raw.hourly.time.indexOf("2026-12-07T18:00");
    raw.hourly.cloud_cover[i] = null;
    raw.hourly.cloud_cover[i + 1] = 90;
    raw.hourly.cloud_cover[i + 2] = 30;
    const n = mapWx(raw).night;
    expect(n.cloud[0]).toBeNull();
    expect(n.cloudAvg).toBe(Math.round(120 / 12));
  });

  it("missing hourly block degrades to an empty night, not a failure", () => {
    const raw = fx.omUs();
    delete raw.hourly;
    expect(mapWx(raw).night).toEqual({ cloud: [], cloudAvg: null });
  });

  it("optional fields fall back: gust -> wind, feels -> t, pop -> 0, direction -> empty", () => {
    const raw = fx.omUs();
    delete raw.current.wind_gusts_10m;
    delete raw.current.apparent_temperature;
    raw.current.wind_direction_10m = null;
    delete raw.daily.precipitation_probability_max;
    const r = mapWx(raw);
    expect(r.cur).toMatchObject({ gust: 8, feels: 42, dir: "" });
    expect(r.daily.map((d) => d.pop)).toEqual([0, 0, 0]);
  });

  it("gust is never below the sustained wind", () => {
    const raw = fx.omUs();
    raw.current.wind_gusts_10m = 2;
    expect(mapWx(raw).cur.gust).toBe(8);
  });

  it.each([
    ["no current block", (r: any) => delete r.current],
    ["no temperature", (r: any) => delete r.current.temperature_2m],
    ["no weather code", (r: any) => (r.current.weather_code = null)],
    ["bad current time", (r: any) => (r.current.time = "garbage")],
    ["daily too short", (r: any) => (r.daily.time = r.daily.time.slice(0, 2))],
    ["daily max missing", (r: any) => (r.daily.temperature_2m_max = [1, 2])],
    ["not an object", () => undefined],
  ])("throws on %s", (_name, mutate) => {
    const raw = fx.omUs();
    const out = mutate(raw);
    expect(() => mapWx(out === undefined && _name === "not an object" ? "oops" : raw)).toThrow();
  });

  it("compass points", () => {
    expect([0, 11, 12, 289, 348, 349, 360, -10].map(compass)).toEqual(["N", "N", "NNE", "WNW", "NNW", "N", "N", "N"]);
  });

  it("upstream URL: rounded coords, units, timezone=auto, past_days=1, forecast_days=3", () => {
    const u = new URL(wxUrl({ lat: "40.71", lon: "-74.01" }, "si"));
    expect(u.origin + u.pathname).toBe("https://api.open-meteo.com/v1/forecast");
    expect(Object.fromEntries(u.searchParams)).toMatchObject({
      latitude: "40.71",
      longitude: "-74.01",
      hourly: "cloud_cover",
      timezone: "auto",
      past_days: "1",
      forecast_days: "3",
      temperature_unit: "celsius",
      wind_speed_unit: "kmh",
    });
  });
});
