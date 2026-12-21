# W2MXL Shack Board — Specification

## 1. Goal
A desk display beside Dad's Yaesu FTDX-3000 / FT-991A that is useful with his PC off (clock, weather,
sky, band conditions) and richer while he operates (ON AIR, FT8 decodes). Fully configurable from a
local web page. Set-and-forget.

Operator profile (from his public QRZ page): licensed 1969; calls WN2MXL, WA2MXL, W2MXL; 40+ years
in commercial HF / military comms; Diamond vertical on the roof; QRZ logbook ~9,842 QSOs / 5,544
confirmed (Dec 2026), mostly **FT8/FT4 on 80, 30, 20 m**; uses eQSL and LoTW; interests include
nature photography and **astrophotography**.

## 2. Architecture
```
Open-Meteo, NWS, HamQSL, NOAA SWPC, POTA, DX cluster ──► Cloudflare Worker "shack-relay" ──► GET /v1/* (small JSON) ──► board
QRZ Logbook API ◄──────────────────────────────────────── board (direct, with Dad's key)
WSJT-X on Dad's PC ── UDP multicast 224.0.0.1:2237 ──────► board (home network only)
Phone / PC browser ◄── http://w2mxl.local (setup site + live preview) ──► board
GitHub Releases ── firmware .bin (Actions on tag) ───────► board OTA (nightly, rollback)
```
- Relay: separate Worker in this repo (independent of the Bills relay). Fetch, trim, cache
  (per-feed TTL), serve last good copy with `"stale": true` on upstream failure.
- Time: NTP + RTC chip fallback. Sun/moon/grayline/twilight computed on the board from the grid square.

## 3. Data sources (verify endpoints, terms and rate limits before use — record in docs/DATA_SOURCES.md)
| Feed | Likely endpoint | Used for | Relay TTL |
|---|---|---|---|
| Open-Meteo | `api.open-meteo.com/v1/forecast` (current, daily, hourly cloud_cover) | Weather now, forecast, night-sky cloud cover | 10 min |
| NWS alerts | `api.weather.gov/alerts/active?point=lat,lon` (needs a User-Agent with contact) | Severe weather | 3 min |
| HamQSL (N0NBH) | `www.hamqsl.com/solarxml.php` | SFI, A, K, band day/night ratings | 60 min |
| NOAA SWPC | `services.swpc.noaa.gov` JSON (planetary K, GOES X-ray) | Space weather alert, aurora chance | 15 min |
| POTA | `api.pota.app/spot/activator` | POTA spots | 2 min |
| DX cluster | a web/CSV cluster feed (e.g. HamQTH) or telnet via Workers TCP sockets | DX spots | 1 min |
| QRZ Logbook | `logbook.qrz.com/api` (`ACTION=STATUS`, `ACTION=FETCH`) — board calls directly | Logbook screen | 15 min |

Relay endpoints (board passes its location/filters as query params; relay caches per unique query):
`/v1/wx?lat&lon`, `/v1/alerts?lat&lon`, `/v1/bands`, `/v1/space`, `/v1/pota?bands&modes`,
`/v1/dx?bands&dxcc`, `/v1/firmware/:channel.json`. Each response ≤ ~1 KB, with `ts` and `poll`.

## 4. WSJT-X integration
- WSJT-X "UDP Server" set to **224.0.0.1**, port **2237**, outgoing interface = his LAN (document
  the exact WSJT-X settings for Dad in the setup page's help text). Multicast lets JTAlert /
  GridTracker keep working.
- Board joins the multicast group (ESP32 AsyncUDP `listenMulticast`). Also allow unicast to the
  board's IP as a fallback setting.
- Protocol: Qt `QDataStream`, big-endian, magic `0xADBCCBDA`, schema 2/3, then message type +
  client id. Parse at minimum: **0 Heartbeat**, **1 Status** (dial frequency, mode, DX call,
  TX enabled, **transmitting**, decoding, sub-mode), **2 Decode** (new, time, SNR, Δt, Δf, mode,
  message, low-confidence), **5 QSO Logged**, **6 Close**. Strings = uint32 length + UTF-8
  (0xFFFFFFFF = null). Write unit tests against captured packets (capture from Rob's own WSJT-X).
- "Active" = a Status or Heartbeat in the last 30 s. ON AIR = `transmitting == true`, or Enable TX on and the last transmission ended under 35 s ago
  (holds for the whole QSO; owner decision 2026-12-08, docs/LEGIBILITY.md).
- Decode coloring: CQ = green; message containing his call = yellow (alert tier); watch-list call,
  DXCC prefix or grid = magenta; everything else gray. Newest at the bottom, 4 lines visible.
- QSO Logged → brief "LOGGED <call>" flash and bump the local QSO counter until the next QRZ fetch.

## 5. Screens (match `assets/mockups/raw/*`; fonts in `tools/mockups/fonts.py` + overrides in `ham.py`)
| Group | Screen | Content | Mockup |
|---|---|---|---|
| Station | Clock | Call (F5) header, big UTC (F5 2×), local time + zone | clock |
| | Boot | WN2MXL → WA2MXL → W2MXL lighting in turn, "LICENSED 1969" | boot.gif |
| | Logbook | QSO total, "N TO 10K" (next milestone), progress bar, confirmed count | logbook |
| | Custom text | Dad's own scrolling lines | — |
| Weather & sky | Weather now | Icon, temp (F5 2×), wind, RH | weather_now |
| | Forecast | 3 days: day, icon color, high, low | forecast |
| | Sun & moon | Sunrise, sunset, grayline window, moon phase | design in style |
| | Night sky | Cloud cover tonight, astronomical dark, moon, aurora chance, "IMAGING: GO" when under his threshold | night_sky |
| | Severe weather | NWS event + expiry, flashing amber/red | design in style |
| Radio | Band conditions | SFI, K; 80-40 / 30-20 / 17-15 / 12-10 with day/night color blocks | bands |
| | Space weather | K ≥ threshold or flare ≥ class: banner | design in style |
| Activity | ON AIR | Red banner, frequency (F3 2×), mode, band, TX | onair.gif |
| | FT8 decodes | Header band + RX, 4 rolling decode lines, colored | decodes |
| | POTA spot | Park ref (F5), activator + state, frequency + mode | pota |
| | DX spot | Call, entity, frequency + mode, spotter age | design in style |
| | Net reminder | Next net name, countdown, frequency, offset/tone | design in style |
| | Contest | Next contest + countdown, then "CONTEST LIVE" | design in style |

Colors (LED-tuned): amber 255,150,0 · green 0,210,70 · red 235,20,35 · yellow 255,205,0 ·
white 230,230,230 · gray 140,140,140 · dark gray 40,40,40 · teal 0,170,200 · navy header 10,30,90.
A **theme** setting swaps the primary text color (amber / green / white) for night-friendly use.
Special: in 2029 show a one-time "60 YEARS LICENSED" screen on his license anniversary (date set in settings).

## 6. Rotation and priority
| Tier | Screens | Rule |
|---|---|---|
| 1 Alerts | ON AIR, severe weather, space weather, decode calling him, watched DX/POTA, net soon (`nets.alertMin` before, default 5 min), logbook milestone | Interrupt now. ON AIR holds for the whole QSO (CALLING YOU, LOGGED and severe weather interrupt it; the others wait until it ends and show then if still current); others 10 s, flash, optional chime, each once per occurrence |
| 2 Live | FT8 decodes, POTA, DX | In rotation only while WSJT-X active / fresh spots exist (one spot per turn); 2× frequency |
| 3 Ambient | Clock, weather, forecast, sun & moon, night sky, bands, logbook, net/contest countdowns (contest off by default), custom text | Dad's playlist order and dwell times (default 8 s, clock 20 s) |
- Night (owner decision 2026-12-20, replaces quiet hours): brightness follows the sun (day level, fading to the night level between sunset and the end of civil twilight, and back up from civil dawn to sunrise); the full rotation runs day and night; silent hours (default 22:00-07:00) silence chimes only.
- BOOT button: double-press = pin current screen; hold 5 s = WiFi setup portal; 3 quick power-cycles = WiFi setup too.
- Stale/missing data → screen drops out of rotation.

## 7. Settings (one JSON on LittleFS; all editable on the setup page)
| Tab | Keys |
|---|---|
| Station | `call`, `prevCalls[]`, `licensedDate`, `name`, `grid`, `tz` (default America/New_York), `clock24`, `bigTime` (utc/local), `hostname` (default w2mxl) |
| Location & weather | `lat`, `lon` (auto from grid, overridable), `units` (F/C, mph/kmh), `nwsAlerts`, `imagingCloudMax` (%) |
| Screens | `screens[]`: `{id, enabled, order, dwell, options{}}` |
| WSJT-X | `enabled`, `mode` (multicast/unicast), `addr`, `port`, `highlightCall`, `watchCalls[]`, `watchDxcc[]`, `watchGrids[]`, `colors{}` |
| Logbook | `qrzKey` (secret, write-only in UI), `milestone` (default 10000), `showConfirmed` |
| Spots | `potaBands[]`, `potaModes[]`, `dxBands[]`, `dxWatch[]`, `maxSpotAgeMin`, `spotAlerts` |
| Nets & events | `nets[]`: `{name, day, time, freq, offset, tone}`; `contests[]`: `{name, start, end}` |
| Display | `brightDay`, `brightNight`, `quietStart`, `quietEnd`, `theme`, `scrollSpeed`, `customText[]` |
| Alerts | per-alert enable, `kThreshold`, `flareClass`, `chime`, `volume` |
| Messages | `enabled`, `allowFrom[]` (family message via relay, Phase 5+) |
| System | WiFi, `fwVersion`, `updateChannel` (stable/beta), check now, backup/restore JSON, test pattern, demo mode, restart, factory reset, optional `pagePassword` |

## 8. Setup web app
- Built into the firmware image (gzipped, so OTA updates it; LittleFS holds only settings) and served at `http://<hostname>.local` (mDNS) and the IP; vanilla HTML/CSS/JS, no CDN,
  mobile-first, under ~150 KB total, works offline from the device.
- Tabs as §7, each with Save (apply live, no reboot) and short help text in plain English for Dad
  (e.g. exactly where the WSJT-X UDP setting lives).
- **Live preview** at the top: canvas showing the current 64×32 frame (`GET /api/frame` → 4 KB RGB565,
  polled ~2 fps), plus "Show this screen now" buttons.
- REST: `GET/POST /api/settings`, `GET /api/status` (WiFi, feeds + ages, WSJT-X active, fw), `GET /api/frame`,
  `POST /api/screen/:id/show`, `GET /api/backup`, `POST /api/restore`, `POST /api/update/check`, `POST /api/reboot`.
- Secrets are never returned by GET (show "set"/"not set").

## 9. Firmware
- Reuse from the Bills Board: HUB75 driver + pin map (ESP32-HUB75-MatrixPanel-DMA, double buffer),
  WiFiManager portal (SSID `W2MXL-BOARD`), NTP, brightness handling, OTA + rollback, partitions, watchdog.
- Tasks: display/render (core 1), network fetchers per feed with backoff (core 0), UDP listener, web server.
- Speaker: short chime WAVs or tones on the speaker header for alerts (volume setting).
- Grid ↔ lat/lon conversion and sun/moon/twilight math on device (unit-tested against known values).
- Demo mode: cycles every screen with fixture data (also used for mockup comparison).

## 10. Testing
- Relay: vitest per feed with saved fixtures; `wrangler dev`.
- WSJT-X: captured packets → parser unit tests; then live test with WSJT-X on Rob's PC.
- Setup app: test on iPhone Safari and a desktop browser.
- Soak: 72 h on Rob's network before gifting; then set up at Dad's with him (WSJT-X setting, grid, QRZ key).

## 11. Phases (stop after each)
1. **Repo + base**: scaffold, port Bills base (driver, portal, NTP, OTA skeleton), settings JSON + defaults, setup site (Station, Screens, Display, System tabs) with live preview, Clock + Boot screens.
2. **Weather & conditions**: relay `/v1/wx`, `/v1/alerts`, `/v1/bands`, `/v1/space`; screens Weather now, Forecast, Sun & moon, Night sky, Severe, Bands, Space; Location tab.
3. **WSJT-X**: parser + tests, ON AIR + Decodes screens, WSJT-X tab, alert tier wiring.
4. **Logbook, spots, schedules**: QRZ Logbook (direct), POTA, DX, Nets, Contests; Logbook/Spots/Nets/Alerts tabs; chimes.
5. **Polish**: rotation tiers, quiet hours, themes, backup/restore, OTA pipeline end-to-end, demo mode, soak test.
