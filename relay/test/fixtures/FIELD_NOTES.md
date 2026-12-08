# Upstream field notes (captured 2026-12-08 03:14-03:17 UTC)

Real responses, unmodified (`*-raw.*`). Test points are generic public places (NYC 40.71,-74.01 and
points inside alert areas that were active at capture time), never the operator's location.
`board/*.json` = what the board receives, built from these captures (`test/board.test.ts` keeps them in step).

| File | What |
|---|---|
| `openmeteo-nyc-us-raw.json` / `-si-raw.json` | Open-Meteo forecast, NYC, exact params of `wxUrl()` (`past_days=1&forecast_days=3`, fahrenheit+mph / celsius+kmh). Local time 22:15 EST, clear night. |
| `nws-alerts-nyc-raw.json` | NWS `/alerts/active?point=40.71,-74.01&status=actual&message_type=alert,update`: no alerts (229 B). |
| `nws-alerts-flood-warning-fl-raw.json` | Point 28.80,-81.27 (Seminole County FL): Flood Warning, Severe / Immediate, **`ends: null`**. |
| `nws-alerts-high-wind-watch-mt-raw.json` | Point 47.50,-111.30 (Montana): High Wind Watch, Severe / Future, onset and ends set. |
| `nws-alerts-out-of-bounds-400-raw.json` | Point 51.50,-0.12 (London): HTTP 400 `Parameter "point" is invalid: out of bounds`. |
| `hamqsl-solarxml-raw.xml` | `www.hamqsl.com/solarxml.php` (N0NBH). |
| `swpc-noaa-planetary-k-index-raw.json` | 3-hour planetary Kp, ~8 days of bins. |
| `swpc-planetary_k_index_1m-raw.json` | 1-minute estimated Kp, last ~6 h. |
| `swpc-xrays-6-hour-raw.json` | GOES-18 primary X-ray flux, 1-minute, both bands, last 6 h (162 KB). |
| `swpc-noaa-scales-raw.json` | NOAA R/S/G scales: `"-1"` yesterday, `"0"` now, `"1".."3"` forecast days. |

## Shapes and surprises (mapping notes; contract unchanged)

### Open-Meteo
1. With `timezone=auto` and the default `timeformat=iso8601`, every time is **local wall clock without an
   offset** (`"2026-12-07T22:15"`, daily `"2026-12-07"`); `utc_offset_seconds` is the current offset.
   The relay picks "today" and tonight's 18:00 by string, so there is no offset arithmetic (DST-safe).
2. `past_days=1&forecast_days=3` returns 4 daily rows (yesterday..+2) and 96 hourly rows. Yesterday is
   needed only before 06:00, when the night in progress began yesterday at 18:00.
3. `current` is a 15-minute value (`interval: 900`); `current.time` is the start of the quarter hour.
4. `precipitation_probability_max` can be `null` (relay sends 0); hourly `cloud_cover` can be `null`
   (relay keeps `null` in `night.cloud` and leaves it out of `cloudAvg`).
5. Response headers carry the free-tier budget: `X-RateLimit-Cost: 1.3` (more variables/days cost more),
   `X-RateLimit-Limit: 600.0` per 60 s window.

### NWS alerts
1. `ends` is often **null** (flood warnings "until further notice"); `expires` is only when the message
   expires (it gets reissued), so the relay does **not** use it as the end: `ends: 0` = no stated end.
2. Multiple features with the same `event` are common (one per polygon / county group); the relay keeps
   the most severe of each event name.
3. `severity` can be `"Unknown"` (mapped to `Minor`); `urgency` is Immediate / Expected / Future / Past / Unknown.
4. `limit` is not a valid query parameter on `/alerts/active` (400). `status` and `message_type` are.
5. Points outside NWS coverage return **HTTP 400 "out of bounds"**; the relay answers `alerts: []`.
6. `cache-control: public, max-age=5`: the API is effectively live.

### HamQSL
1. `<updated>` is the time the XML was **generated** (it changed between two fetches 2 minutes apart),
   not when the data last changed. N0NBH: flux updates hourly, the rest every 3 hours.
2. Values have leading spaces (`<aindex> 9</aindex>`); `kindexnt` can be `No Report`.
3. Band names are `80m-40m` .. `12m-10m`, `time="day"|"night"`, values `Good|Fair|Poor`.
4. Served behind Sucuri (`x-sucuri-cache: HIT`); a block page would be HTML (relay rejects it).

### NOAA SWPC
1. `products/noaa-planetary-k-index.json` is now an **array of objects** (`time_tag`, `Kp`, `a_running`,
   `station_count`); older SWPC products were arrays of arrays with a header row. The relay accepts both.
2. 3-hour bins are labelled by their **start** time and the current bin is already present (at 03:14 the
   `00:00` bin was there). `time_tag` has no `Z` but is UTC.
3. The 1-minute product's `estimated_kp` (0.00 here) can differ from the official 3-hour Kp for the same
   period (1.00): it is a nowcast. `kp` = latest 1-minute estimate; `kpMax24` = max of the last 8
   three-hour bins and `kp`.
4. X-ray: two rows per minute, `energy` `"0.05-0.4nm"` (short) and `"0.1-0.8nm"` (long, used for the
   flare class). `electron_contaminaton` (sic) flags the short band. Class is truncated (C1.06e-6 = "C1.0").
5. All files: `cache-control: max-age=60`; newest 1-minute data was 3-5 minutes old at fetch time.
