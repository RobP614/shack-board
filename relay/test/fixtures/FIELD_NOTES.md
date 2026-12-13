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
| `pota-activator-raw.json` | `api.pota.app/spot/activator` captured 2026-12-13 22:59 UTC, **trimmed to 15 of 49 records** (otherwise unmodified): RBN and human spots, CW/SSB/FT8/FT4, a JP and AR RBN spot, a CA spot, a multi-park spot (`US-ID,US-UT`), one spot older than 30 min at capture + 1 min. |
| `hamqth-spots-raw.json` | `www.hamqth.com/api/v2/spots` (no params, so the default 60 newest, **all bands**: 5 are 2 m) captured 2026-12-13 22:59 UTC, unmodified. |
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

### POTA (api.pota.app/spot/activator)
1. Plain JSON **array** (49 records, 22 KB), no envelope, no auth. Fronted by CloudFront (`x-cache: Hit from
   cloudfront`, `age` 2-10 s on five fetches); `access-control-allow-origin: *`; no `cache-control`.
2. Fields used: `activator`, `reference`, `parkName`, `name`, `locationDesc`, `frequency`, `mode`, `spotTime`,
   `source`, `comments`, `invalid`. Others present and ignored: `spotId`, `spotter`, `otherReferences`, `grid4/6`,
   `latitude/longitude`, `count`, `expire`.
3. **`parkName` was null in every record**; the park name is in `name`. The relay uses `parkName` when present, else `name`.
4. `frequency` is a **string** in kHz (`"14074"`, `"14033.99"`); `mode` is `SSB|CW|FT8|FT4` here (SSB is never USB/LSB).
5. **`spotTime` has no `Z`** (`"2026-12-13T22:54:28"`). Treated as UTC: the HTTP `Date` at capture was 22:59:10 and
   the newest spots were 22:59:08-22:59:09, i.e. seconds old only when read as UTC. Assumption, not documented by POTA.
6. The array is **not sorted** by time; the relay sorts newest first. One record per activator in the capture.
7. `locationDesc` can list several parks' regions (`"US-ID,US-UT"`; `reference` is the first park). Non-US/CA prefixes
   seen: `JP-`, `AR-`. `source`: `RBN`, `Web`, `GT2`, `POTACAT`, `Ham2K Portable Logger`, `Ham2K Logger`, `hunterlog`, `OpenX6X00`.
8. Many human spots are "QRT" comments (activator signing off). The relay does not drop them (not in the brief).
9. RBN spots arrive as `comments: "RBN -15 dB via N7TUG-#"`; `spotter` carries the skimmer.

### HamQTH v2 spots (www.hamqth.com/api/v2/spots)
Verified against the developer guide (`/developers`, tab "API v2") and the OpenAPI document (`/api/v2/openapi.json`) on 2026-12-13.
1. No login, no key. Response `{"spots":[...]}`, newest first, `access-control-allow-origin: *`, `cache-control: no-cache, private`.
2. Query params (all optional, comma lists, case-insensitive): `bands` (`160M ... 6M, 4M, 2M, 70CM, <160M, 33CM+`...),
   `modes` (`CW, SSB, DIGI`), `cont`, `fromCont`, `waz`, `itu`, `calls` (max 30), `lotw`, `eqsl`, `limit`
   (1-200, default 60), `include=locations`, `format=json|xml`. There is **no DXCC-number filter** upstream, which is
   why `dxcc=` is a relay-side watch flag. An unknown value is HTTP **422** with a JSON problem body
   (`bands=99M` -> `Unknown value "99M"`). A spot of unknown mode passes any `modes` filter.
3. Fields: `spotter`, `dxcall`, `freq` (kHz **number**, e.g. `28372.5`), `band` (`"10M"`), `mode` (`CW|SSB|DIGI|null`),
   `comment` (may be `""`), `time` (`"2026-12-13T22:59:00Z"`, UTC with `Z`, whole minutes), `dxcc` (ADIF entity number),
   `country`, `continent`, `lotw`, `eqsl`.
4. Many spots share the same minute, so sort ties by callsign. Default 60 spots span only ~7 minutes on a busy
   10 m day; `limit=200` with the HF `bands` list spanned ~22 minutes, so a 30-minute window is well covered.
5. 49 of the 60 captured spots were 10 m; the relay asks upstream for HF bands only (`bands=160M,...,6M`) so VHF never uses up the 200.
6. Guide: "Spots come in every few seconds; please do not ask more often than every 15 seconds."
