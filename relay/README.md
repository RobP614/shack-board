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
| `GET /v1/wx?lat&lon&units=us\|si` | 10 min | `cur{t,feels,rh,wind,gust,dir,code,day}`, `daily[3]{dow,hi,lo,code,pop}`, `night{cloud[13],cloudAvg}`, `utcOffset` | Open-Meteo |
| `GET /v1/alerts?lat&lon` | 3 min | `alerts[<=3]{event,sev,urg,onset,ends}` most severe first | NWS |
| `GET /v1/bands` | 60 min | `sfi,a,k,updated,bands{"80-40":{d,n},...}` (`G`/`F`/`P`) | HamQSL (N0NBH) |
| `GET /v1/space` | 15 min | `kp,kpMax24,xray,xrayMax6h,g,r` | NOAA SWPC |
| `GET /v1/firmware/beta.json`, `/stable.json` | 60 s | `version,url,sha256[,now]` from the GitHub release tagged `channels` | GitHub |
| `GET /` | | endpoint list | |

- `lat`/`lon`: decimal degrees, rounded to 2 decimals before caching and before any upstream call.
  `units` defaults to `us` (°F, mph); `si` = °C, km/h.
- `night.cloud`: hourly cloud cover % from 18:00 to 06:00 local inclusive (13 values; `null` if missing);
  tonight, or before 06:00 the night in progress. `cloudAvg` is their mean (`null` if none).
- `alerts[].ends`: epoch s, `0` when NWS gives no end ("until further notice"). Points outside the US get
  `alerts: []`. A stale copy drops alerts that have ended since it was cached.
- A stale firmware manifest never carries `now: true`.
- Response header `x-relay-cache`: `memory` | `cache` | `miss` | `stale` (debugging only).

## Layout

- `src/index.ts` routing only (the entry module may export only the default handler).
- `src/cache.ts` per-query cache: in-isolate map + Cache API, last-good copy (7 days), stale hold 60 s,
  one upstream build per key at a time.
- `src/feeds/{wx,alerts,bands,space}.ts` upstream URL, fetch and a pure `map*()` per feed.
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
