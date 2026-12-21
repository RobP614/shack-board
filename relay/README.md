# shack-relay

Cloudflare Worker that turns public weather and propagation feeds into small (< 1 KB) JSON for the
W2MXL Shack Board, and proxies the firmware OTA manifest. Contract: `../docs/ARCHITECTURE.md` §7.
Upstream terms, rate limits and freshness: `../docs/DATA_SOURCES.md`. Real upstream shapes:
`test/fixtures/FIELD_NOTES.md`.

## Endpoints

Every response is JSON with `v:1`, `ts` (epoch s the relay built it from upstream), `poll` (seconds until
the relay's copy expires, at least 60) and `stale` (true = upstream failed, this is the last good copy).
Upstream failure with nothing cached: HTTP 503 `{v, ts, poll:60, stale:true, error}`. Bad query: 400 with
the same shape. CORS `*` on everything.

| Path | TTL | Body (besides the envelope) | Upstream |
|---|---|---|---|
| `GET /v1/wx?lat&lon&units=us\|si` | 10 min | `cur{t,feels,rh,wind,gust,dir,code,day}`, `daily[3]{dow,hi,lo,code,pop}`, `night{cloud[13],cloudAvg}`, `utcOffset`, optional `hourly{t0,cloud[48]}` | Open-Meteo |
| `GET /v1/alerts?lat&lon` | 3 min | `alerts[<=3]{event,sev,urg,onset,ends}` most severe first | NWS |
| `GET /v1/bands` | 60 min | `sfi,a,k,updated,bands{"80-40":{d,n},...}` (`G`/`F`/`P`) | HamQSL (N0NBH) |
| `GET /v1/space` | 15 min | `kp,kpMax24,xray,xrayMax6h,g,r` | NOAA SWPC |
| `GET /v1/pota?bands&modes&rbn&calls` | 60 s | `spots[<=20]{call,ref,park,loc,st,freqKhz,mode,time,src,comment[,watch]}` newest first (watched first), last 30 min, QRT spots dropped | POTA (api.pota.app) |
| `GET /v1/dx?bands&modes&dxcc&calls&pfx` | 60 s | `spots[<=20]{call,freqKhz,band,mode,spotter,time,comment,dxcc,country,cont[,watch]}` HF + 6 m, newest first (watched first), last 30 min | HamQTH |
| `GET /v1/firmware/beta.json`, `/stable.json` | 60 s | `version,url,sha256[,now]` from the GitHub release tagged `channels` | GitHub |
| `GET /` | | endpoint list | |

- `lat`/`lon`: decimal degrees, rounded to 2 decimals before caching and before any upstream call.
  `units` defaults to `us` (°F, mph); `si` = °C, km/h.
- `night.cloud`: hourly cloud cover % from 18:00 to 06:00 local inclusive (13 values; `null` if missing);
  tonight, or before 06:00 the night in progress. `cloudAvg` is their mean (`null` if none).
- `hourly` (added 2026-12, optional and additive): 48 hourly cloud cover values (%, `null` if missing) from 12:00
  local yesterday; `t0` is the UTC epoch (s) of the first. It covers the night in progress and tonight whatever
  the darkness times are (the board's clear-hours window on the night sky screen). Left out when Open-Meteo does
  not return those hours; boards from before it ignore it, and boards after it fall back to `night.cloud`.
- `alerts[].ends`: epoch s, `0` when NWS gives no end ("until further notice"). Points outside the US get
  `alerts: []`. A stale copy drops alerts that have ended since it was cached.
- A stale firmware manifest never carries `now: true`.
- Spot feeds (`/v1/pota`, `/v1/dx`): the cached body is the unfiltered spot list (one upstream fetch per minute for
  everyone). The optional query is applied to it on every request, so no query shape costs an upstream call.
  `bands` = meters (`20,40` or `20M,40M`; 160-6), `modes` = `CW`, `SSB` (SSB/USB/LSB/PHONE), `DATA`/`DIGI`
  (FT8/FT4/RTTY/PSK/DIGI...), or an exact mode such as `FT8`; a spot with unknown mode passes any mode filter.
  `rbn=0` drops RBN-sourced POTA spots. `calls=` (both feeds; `dxcc=` and `pfx=` DX only) never filters: it sets `watch:true` on matching
  spots and ranks them **first** (newest first among them, then the rest), then the cap of 20 is applied, so a watched
  spot is never cut by the cap. DX matches `dxcc=` numbers, callsigns (portable forms match) or `pfx=` call prefixes (1-5 letters/digits, on the DX part of the call: `VP8/G4ABC` is VP8, `G4ABC/VP8` is G4ABC). POTA `calls=` entries match the
  activator's base call (`/P`, `/M`, `/QRP`... ignored, case-insensitive) or a park reference (`US-4398`), including the other
  parks of a multi-park activation. At most 30 entries; bad values are HTTP 400. POTA spots whose comment says
  `QRT` (whole word, any case) are dropped: the activation ended. Other filters still apply to watched spots. `time` is epoch s; `freqKhz` a number; comments are at most 40 chars. Response about
  3 KB for 20 spots (the 1 KB limit applies to the other feeds). The POTA `spotTime` has no zone and is read as UTC.
  **Attribution:** the DX feed is HamQTH data; credit "Data provided by HamQTH.com" wherever it is shown.
- Response header `x-relay-cache`: `memory` | `cache` | `miss` | `stale` (debugging only).

## Layout

- `src/index.ts` routing only (the entry module may export only the default handler).
- `src/cache.ts` per-query cache: in-isolate map + Cache API, last-good copy (7 days), stale hold 60 s,
  one upstream build per key at a time.
- `src/feeds/{wx,alerts,bands,space,pota,dx}.ts` upstream URL, fetch and a pure `map*()` per feed; `src/feeds/spots.ts` shared band/mode/query helpers for the two spot feeds.
- `src/firmware.ts` manifest fetch + validation. `src/http.ts` fetch with 8 s timeout, User-Agent, responses.
- `test/fixtures/*-raw.*` real upstream captures; `test/fixtures/board/*.json` what the board receives
  (the firmware simulator's offline mode reads these; `test/board.test.ts` keeps them in step).

## Local dev and tests

```sh
cd relay
npm ci
npm test              # vitest inside workerd (@cloudflare/vitest-pool-workers)
npx tsc --noEmit      # typecheck
npx wrangler dev      # http://localhost:8787, calls the real upstreams
curl "http://localhost:8787/v1/wx?lat=40.71&lon=-74.01"
```

Use a generic test point (40.71,-74.01 is lower Manhattan), never the board's real location.
`wrangler dev` keeps its Cache API state in `.wrangler/` (git-ignored); delete it for a cold start.

## Deploy (Rob)

Deploy from a clean worktree at a commit whose tests pass, never from a working tree mid-edit.

1. `cd ~/Documents/ShackBoard && git worktree add --detach ../shack-relay-deploy main` — clean checkout of the tested commit (use a commit hash instead of `main` to pin one).
2. `cd ../shack-relay-deploy/relay && npm ci` — exact dependency versions from the lockfile.
3. `npm test && npx tsc --noEmit` — must pass before deploying.
4. `npx wrangler whoami || npx wrangler login` — log in only if not already.
5. `npx wrangler deploy` — publishes the Worker `shack-relay`.
6. `curl -s "https://shack-relay.robp614.workers.dev/v1/wx?lat=40.71&lon=-74.01"; echo` — weather (expect `"v":1`).
7. `curl -s "https://shack-relay.robp614.workers.dev/v1/alerts?lat=40.71&lon=-74.01"; echo` — alerts.
8. `curl -s https://shack-relay.robp614.workers.dev/v1/bands; echo; curl -s https://shack-relay.robp614.workers.dev/v1/space; echo` — bands and space.
9. `curl -s https://shack-relay.robp614.workers.dev/v1/firmware/stable.json; echo` — 503 until CI has published the `channels` release, then the manifest.
10. `cd ~/Documents/ShackBoard && git worktree remove ../shack-relay-deploy` — clean up.

If the workers.dev subdomain is not `robp614`, `wrangler deploy` prints the real URL; the board's
`SB_RELAY_BASE` build flag must match it.
