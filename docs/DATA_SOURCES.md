# Data sources

Every feed is free and public. The relay (`relay/`) is the only thing that calls them (except QRZ,
which the board calls directly with Dad's key). It sends a fixed User-Agent,
`shack-board (https://github.com/RobP614/shack-board)`, to every upstream and nothing personal:
the board's location reaches upstreams only as lat/lon rounded to 2 decimals (about 1 km).

Checked 2026-12-08 (UTC; POTA and HamQTH 2026-12-13) by reading the pages linked below and fetching real responses (saved in
`relay/test/fixtures/`, notes in `relay/test/fixtures/FIELD_NOTES.md`).

## Summary

| Feed | Relay endpoint | Upstream cadence | Relay TTL | Our request rate | Attribution |
|---|---|---|---|---|---|
| Open-Meteo forecast | `/v1/wx` | current: 15 min; models hourly-ish | 10 min | <= 6/h per location and units | **Required** (CC BY 4.0) |
| NWS active alerts | `/v1/alerts` | live (`max-age=5`) | 3 min | <= 20/h per location | Not required; don't present as official / imply endorsement |
| HamQSL solar XML (N0NBH) | `/v1/bands` | flux hourly, rest 3-hourly | 60 min | <= 1/h total | **Requested** ("Credit to HAMQSL.com") |
| NOAA SWPC JSON | `/v1/space` | 1 min (3-5 min latency) | 15 min | <= 4/h x 4 files total | Not required (public domain) |
| POTA activator spots | `/v1/pota` | live (CloudFront-cached, `age` 2-10 s seen) | 60 s | <= 60/h total (one shared fetch) | None published; credit "Parks on the Air" is courteous |
| HamQTH DX cluster spots (v2) | `/v1/dx` | spots arrive every few seconds; DX spider saved every 15 s | 60 s | <= 60/h total (one shared fetch) | **Required** ("Data provided by HamQTH.com") |
| GitHub release "channels" | `/v1/firmware/:channel.json` | on release | 60 s | <= 60/h per channel | n/a |

"Per location" = per unique rounded lat/lon. One board at one location therefore costs about
144 Open-Meteo calls a day, far under the free tier.

## Open-Meteo forecast

- Endpoint: `GET https://api.open-meteo.com/v1/forecast`
- Params (exact, `relay/src/feeds/wx.ts`):
  `latitude=<2dp>&longitude=<2dp>`
  `&current=temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,wind_gusts_10m,wind_direction_10m,weather_code,is_day`
  `&hourly=cloud_cover`
  `&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max`
  `&timezone=auto&past_days=1&forecast_days=3`
  `&temperature_unit=fahrenheit&wind_speed_unit=mph` (`units=us`) or `celsius` / `kmh` (`units=si`)
- Terms: <https://open-meteo.com/en/terms>. The **free API is for non-commercial use only**: fewer than
  10,000 calls/day, 5,000/hour, 600/minute (also 300,000/month in the comparison table). A private
  gift display with no ads or subscription is non-commercial use by their own examples ("personal home
  automation", "private ... apps that do not have subscriptions or advertising"). They "reserve the right
  to block applications and IP addresses that misuse our service without prior notice". Limits apply per
  IP and application; for Cloudflare Workers "we apply limits per Cloudflare user". Response headers show
  the budget (`X-RateLimit-Limit: 600.0` per 60 s, `X-RateLimit-Cost: 1.3` for our request).
- Licence / attribution: <https://open-meteo.com/en/licence>. Data is **CC BY 4.0**: "You must include a
  link next to any location Open-Meteo data are displayed", e.g.
  `<a href="https://open-meteo.com/">Weather data by Open-Meteo.com</a>`.
  The LED panel can't show a link, so the **setup page must show "Weather data by Open-Meteo.com"
  (linked)**, ideally next to the location / weather settings and in an About/credits section.
- Freshness: `current` is a 15-minute value (`interval: 900`, `current.time` = quarter-hour start). At
  22:15 local the capture returned `current.time = 22:15`. Our 10-minute TTL is about one current
  interval; shorter would not show newer data.
- Commercial note: if the board ever became a product or the relay were shared with others, this would
  need a paid Open-Meteo plan. Nothing to do for one gift board.

## NWS active alerts (api.weather.gov)

- Endpoint: `GET https://api.weather.gov/alerts/active?point=<lat>,<lon>&status=actual&message_type=alert,update`
  (`limit` is not accepted on this endpoint: 400.)
- Headers: `User-Agent: shack-board (https://github.com/RobP614/shack-board)`, `Accept: application/geo+json`.
- Terms: <https://www.weather.gov/documentation/services-web-api>: open data, free for any purpose; a
  User-Agent identifying the app is required (contact info recommended, ours is the repo URL). Rate limit
  "is not public information, but allows a generous amount for typical use"; on excess the request errors
  and may be retried "typically within 5 seconds". "Proxies are more likely to reach the limit" (the relay
  is one, but at a few requests per minute at most).
  <https://www.weather.gov/disclaimer>: public domain; don't claim it as your own, don't imply NOAA/NWS
  endorsement, don't modify it and present it as official. Polling guidance: "If you are querying a service
  for short fused warnings it may make sense to query our service once or twice a minute"; don't retry a
  failure the next second. Our 3-minute TTL and the board's 10-60 s backoff fit.
- Coverage: US points only. Elsewhere the API returns HTTP 400 "out of bounds"; the relay maps that to
  `alerts: []` (the setup page's `nwsAlerts` switch is the real off switch).
- Freshness: responses are `max-age=5`, i.e. live. `poll` tells the board to come back when the relay's
  copy expires, so a new warning reaches the board within about 3-4 minutes.
- Attribution: not required. Suggest the setup page credits "Alerts: NOAA National Weather Service" and
  the severe screen never looks like an official NWS product (no NWS/NOAA logos; none are planned).

## HamQSL solar XML (N0NBH)

- Endpoint: `GET https://www.hamqsl.com/solarxml.php` (no params).
- Terms: <https://www.hamqsl.com/solar.html>, section "Solar-Terrestrial Data XML or RSS Feeds":
  "these feeds will last as long as I do not hear grief from my ISP provider. If I do they are gone!! So
  please only select to update every hour - that is the update period for the flux parameters (rest are
  3-hour updates). Credit to HAMQSL.com would be appreciated." Elsewhere on the page: "I do not mind the
  use of any of this information on your sites, but you must leave the credit to all people (me and the
  others) intact." Site footer: "© Copyright Paul L Herrman 2004-2024, All Rights Reserved."
- Our use: one fetch per hour for the whole relay (60-minute TTL, shared by every board), which is exactly
  what N0NBH asks for. **Do not lower this TTL.**
- Attribution: credit requested. Recommend "Band conditions: N0NBH / HAMQSL.COM" on the setup page, and if
  space allows a short `N0NBH` credit on the Bands screen (the mockup has none today; Rob to decide).
- Freshness: `<updated>` is the XML **generation** time (it changed between fetches 2 minutes apart), not
  when the numbers changed; treat it as "fetched at". SFI hourly, A/K and band ratings every 3 hours, so a
  60-minute TTL loses nothing.
- Risk: single volunteer-run source behind Sucuri; it may disappear. If it does, the Bands screen drops out
  (the board keeps the last data with its age for 6 h). A fallback could compute ratings from SWPC SFI/K,
  but that is not built.

## NOAA SWPC (services.swpc.noaa.gov)

- Endpoints (all `GET`, no params; `relay/src/feeds/space.ts`):
  - `https://services.swpc.noaa.gov/products/noaa-planetary-k-index.json` (required): 3-hour Kp, ~8 days, 4.4 KB.
  - `https://services.swpc.noaa.gov/json/planetary_k_index_1m.json` (optional): 1-minute estimated Kp, 28 KB.
  - `https://services.swpc.noaa.gov/json/goes/primary/xrays-6-hour.json` (required): GOES X-ray flux, 162 KB.
  - `https://services.swpc.noaa.gov/products/noaa-scales.json` (optional): current R/S/G scales, 1 KB.
  If an optional file fails, `kp` falls back to the latest 3-hour bin and G/R are derived from Kp / X-ray.
- Terms: SWPC is part of the NWS; NOAA/NWS information is public domain per
  <https://www.weather.gov/disclaimer> (same conditions as NWS above). No published rate limit; the same
  "know your refresh frequency" guidance applies. (`https://www.swpc.noaa.gov/disclaimer` returns 404;
  no SWPC-specific terms page was found.)
- Freshness: every file is `cache-control: max-age=60`, regenerated each minute. At 03:15Z the newest
  1-minute Kp was 03:10 and the newest X-ray 03:13 (3-5 minutes latency). The 3-hour Kp bin for the
  current period is published (and revised) while it is in progress. Our 15-minute TTL means a flare
  reaches the board up to about 20 minutes late; fine for a banner, too slow for anything time-critical.
- Attribution: not required. Suggest "Space weather: NOAA SWPC" on the setup page.

## POTA activator spots (api.pota.app)

- Endpoint: `GET https://api.pota.app/spot/activator` (no params, no auth; plain JSON array, about 22 KB, 49 records at capture).
- Terms / rate limit: **none published.** Checked 2026-12-13: `api.pota.app/` and `docs.pota.app/docs/api.html`
  return HTTP 403 to a plain fetch, so no terms page was readable; responses carry no `cache-control` and no
  `x-ratelimit-*`. The API is open (`access-control-allow-origin: *`) and fronted by CloudFront (`x-cache: Hit
  from cloudfront`, `age` 2, 4, 7, 10 s on fetches). Our use: one fetch per minute for the whole relay (60 s TTL,
  every board and every query shape shares it), identifying User-Agent, last good kept 7 days, stale hold on failure.
  Rob is emailing POTA to ask (draft in `docs/PHASE4_PLAN.md`); reduce the rate if they say so.
- Verified against the real capture (`relay/test/fixtures/pota-activator-raw.json`, notes in FIELD_NOTES): field names,
  `frequency` is a string in kHz, `parkName` is null (park name is in `name`), `spotTime` has **no zone and is read as UTC**
  (the newest spots were 1-2 s old against the HTTP `Date` only under that reading; POTA does not document it), the array
  is unsorted (relay sorts), `locationDesc` can hold several regions.
- Freshness: spots are seconds old. The relay drops spots older than 30 min (at build and again at serve time) and caps
  the answer at 20, newest first.
- QRT: 18 of 49 captured spots had a comment containing `QRT` (activator signing off). POTA lists the latest spot per
  activator, so the relay drops any spot whose comment matches `\bQRT\b` (case-insensitive) and older spots of the same
  activator and park. The cap and `calls=` watch ranking are applied after that.
- Attribution: not required. Suggest "Spots: Parks on the Air" on the setup page and the POTA screen. No POTA logos.
- Risk: an API without a stability promise; if it changes shape, `/v1/pota` returns last good then 503 and the POTA
  screen drops out of rotation.

## HamQTH DX cluster spots (www.hamqth.com API v2)

- Endpoint: `GET https://www.hamqth.com/api/v2/spots?bands=160M,80M,60M,40M,30M,20M,17M,15M,12M,10M,6M&limit=200`
  (no login, no key). The relay always sends this one URL; board query params (`bands`, `modes`, `dxcc`, `calls`, `pfx`) are
  applied by the relay afterwards, so the upstream sees one request per minute in total.
- Terms (<https://www.hamqth.com/developers>, "For application developers"): "HamQTH and its API are free: no fees,
  no keys to buy. All we ask in return: if your application, website or device uses data from HamQTH ... say so
  somewhere your users can see it, e.g. 'Data provided by HamQTH.com'". Rate: "Spots come in every few seconds; please
  do not ask more often than every 15 seconds." Our TTL is 60 s (4x slower than the minimum).
- **Attribution required**: show "Data provided by HamQTH.com" on the setup page and on the DX screen (or its footer),
  and in the README/about text. Rob to decide placement; the 64x32 mockup has no room, so the setup page is the minimum.
- Verified 2026-12-13 against the developer guide, `https://www.hamqth.com/api/v2/openapi.json` and live calls
  (capture `relay/test/fixtures/hamqth-spots-raw.json`, 60 spots, no params): response `{"spots":[...]}` newest
  first; fields `spotter, dxcall, freq (kHz number), band ("10M"), mode (CW|SSB|DIGI|null), comment, time (UTC, "...Z"),
  dxcc (ADIF number), country, continent, lotw, eqsl`. Query params: `bands` (list incl. `160M..6M`), `modes`
  (`CW,SSB,DIGI`), `cont`, `fromCont`, `waz`, `itu`, `calls` (max 30), `lotw`, `eqsl`, `limit` 1-200 (default 60),
  `include=locations`. No DXCC-number filter exists upstream. Bad values are HTTP 422 (checked `bands=99M`).
  With the HF `bands=` list and `limit=200` the spots covered about 22 minutes on a busy 10 m day.
- Fallback: **none.** The alternative public DX feeds have no published terms, so they are not used. If HamQTH fails the
  relay serves the last good copy with `stale:true` (spots older than 30 min are dropped at serve time, so a long outage
  shows an empty list) and the DX screen drops out of rotation.

## GitHub release "channels" (OTA manifests)

- `https://github.com/RobP614/shack-board/releases/download/channels/<beta|stable>.json`, written by CI,
  302 to GitHub's asset CDN. Validated (semver, `https://github.com/...` url, 64-hex sha256; `now` only
  when exactly `true`) and cached 60 s. Not live yet at the time of writing (404 until the first release).

## Not yet verified (Phase 4)

QRZ Logbook API: to be checked and added here before Phase 4 uses it. (POTA and HamQTH are above.)
