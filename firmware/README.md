# W2MXL Shack Board firmware

PlatformIO project (Arduino framework, pioarduino platform) for the Waveshare ESP32-S3-RGB-Matrix
(N32R16: 32 MB flash, 16 MB PSRAM) driving the 64x32 P3 HUB75 panel. Phase 1: panel, WiFi setup portal,
NTP + RTC clock, settings on LittleFS, the setup page and its API, OTA skeleton, crash guard, and the
clock / boot / test-pattern screens. Phase 2: relay feeds (weather, NWS alerts, band conditions, space weather),
sun / moon / grayline / aurora math, and the weather_now, forecast, sun_moon, night_sky, bands, severe and space
screens. Phase 3: WSJT-X over UDP (ON AIR, FT8 decodes, CALLING YOU, LOGGED; the WSJT-X tab; v2 system screens).
Every screen is drawn under the v2 legibility rules (`docs/LEGIBILITY.md`): bold B8 / B12 / B16 fonts,
at most three rows, two pages per item. The source of truth is `docs/SPEC.md`, `docs/ARCHITECTURE.md` and, for
pixels, `tools/mockups/v2.py`.

```
include/        config.h (every tunable), pins.h (HUB75 + I2C pin map)
src/core/       portable C++17: no Arduino headers. Settings, time zones, screens, rotation, demo, the HTTP API,
                OTA decisions, crash guard, astro (sun/moon/grid), feeds (parsing, schedule, backoff, freshness).
                Built by the firmware, the native tests AND the Mac simulator.
src/hal/        ESP32-only glue: display, net (WiFi), rtc + timekeeper, storage (LittleFS), web, ota, fetch (relay
                feeds), watchdog, health
src/main.cpp    setup()/loop() and the serial commands
data/           the setup web app (compiled into the app image at build time; owned by the web side, see webdev/)
webdev/         schema.json (the ONE settings schema), mock API, frames.json (preview frames from the simulator)
sim/            Mac simulator (plain Makefile, clang, libcurl); sim/fixtures = hand-written relay payloads
test/           native Unity tests (+ generated golden frames, tz / astro cases, fixtures in test/gen)
tools/          version.py, gen_schema.py (+ pre-script), gen_fonts.py, gen_icons.py, gen_expected.py (all three from
                tools/mockups/v2.py), gen_tz_cases.py,
                gen_astro_cases.py, gen_fixtures.py, serial_cmd.py; WSJT-X: wsjtx_fake.py, wsjtx_capture.py,
                wsjtx_proto.py (shared encoder/decoder), gen_wsjtx_captures.py
```

## Build, test, simulate

```sh
cd firmware
pio run -e dev                 # bench board: beta channel, dev tools (serial P / H fault injection)
pio run -e gift                # Dad's board: stable channel, no dev tools
pio run -e demo                # like dev, boots straight into demo mode
pio test -e native             # host tests (v2 golden frames, bold check, paging, settings, time zones, API, OTA, astro, feeds,
                               # WSJT-X parser + fuzz, rotation tiers)

cd sim && make run             # simulator: http://localhost:8064 (setup page + full API + live preview)
./sb-sim --ansi                # also draws the panel in the terminal
./sb-sim --fixtures fixtures   # feeds from sim/fixtures (default: ../../relay/test/fixtures/board, the relay's own)
./sb-sim --relay http://localhost:8788   # live feeds from `cd relay && npx wrangler dev --port 8788`
./sb-sim --no-wsjtx            # do not listen for WSJT-X (by default it listens like the board, 224.0.0.1:2237)
make frames                    # rewrite ../webdev/frames.json (commit it when screens change)
```

### WSJT-X without a radio

```sh
cd firmware/sim && make run                                  # terminal 1
python3 firmware/tools/wsjtx_fake.py --speed 5               # terminal 2: a scripted FT8 QSO, 3 s periods
python3 firmware/tools/wsjtx_fake.py --unicast 192.168.1.50  # straight to a board set to "Straight to this board"
python3 firmware/tools/wsjtx_capture.py --show               # record (and print) what WSJT-X really sends
python3 firmware/tools/wsjtx_capture.py --show --read FILE   # decode a capture
```

The fake sends Heartbeat / Status / Decode / QSO Logged / Close as WSJT-X 2.7 does: RX, a CQ (ON AIR), K9ABC answers
(no CALLING YOU: he transmitted in the last 3 min), report, RR73, 73 + QSO Logged (LOGGED), then Close. The setup page's WSJT-X tab shows what the board
hears. Captures go in `firmware/test/captures/*.jsonl`; `python3 firmware/tools/gen_wsjtx_captures.py` turns them
into `test/gen/wsjtx_captures.h` and `test_wsjtx` then requires each one to parse (`--construct` rewrites
`constructed.jsonl`, the datagrams built from NetworkMessage.hpp). **Still needed: a real capture from Rob's PC.**

The simulator runs the same core `FeedRunner` as the board. Offline (the default) it serves `<feed>.json`, else the
first `<feed>_*.json`, from the fixtures folder with every timestamp moved to "now", so alerts stay in effect; wx
files are US units and are converted when the Location tab says Celsius. Set a grid square (Station tab) or a
latitude/longitude (Location tab) first: weather and alerts need a location. `--relay` accepts plain http (for
`wrangler dev`); the board itself only ever uses HTTPS.

`make frames` writes every page of every registered screen with the demo data (`"page"`; page 1 is also
`main: true`), the dim half of each alert pulse (`"pulse"`), the boot sequence with its timings (`"ms"`), variants
(weather icons, other settings, clock_big, day bands, no-go, unknown data) and a `screens` list with the same fields
as `GET /api/screens` plus `pages`. It fails if a page has no frame. `webdev/mock-api.js` takes its screen list from
there and cycles each screen's pages within its dwell like the board, so the mock never drifts from the firmware. Rebuild the one-file demo with `python3 webdev/build_standalone.py` (writes `webdev/dist/setup-demo.html`).

Every build also runs `tools/gen_webassets.py`: it gzips each file in `data/` into `src/hal/webassets_gen.*`
(gitignored; rewritten only when `data/` changes, and checked byte-for-byte against `data/` after every run).
`python3 tools/gen_webassets.py --check` exits 1 if the generated files are stale.

Every build runs `tools/gen_schema.py` first: it turns `webdev/schema.json` into `src/core/schema_gen.*` (the
validation table and the `/api/schema` payload). Change settings in schema.json, never in C++.

Golden frames, font and icon tables are generated from `tools/mockups/v2.py` and `fonts.py` (needs Pillow:
`python3 -m venv tools/.venv && tools/.venv/bin/pip install -r tools/requirements.txt` at the repo root). `ham.py`
is v1 history; nothing is generated from it any more.

```sh
tools/.venv/bin/python tools/mockups/v2.py               # assets/mockups/v2 (frames, LED previews, compare sheets) + bold check
tools/.venv/bin/python firmware/tools/gen_fonts.py       # src/core/fonts_gen.*: B8, B12, B16, S5 (+ F3, F5 for the test card)
tools/.venv/bin/python firmware/tools/gen_icons.py       # src/core/icons_gen.* from v2.py ICONS
tools/.venv/bin/python firmware/tools/gen_expected.py    # test/gen/expected_frames.h from v2.py (asserts it matches v2/raw)
python3 firmware/tools/gen_tz_cases.py                   # test/gen/tz_cases.h from the Mac's tz database
python3 firmware/tools/gen_astro_cases.py                # test/gen/astro_cases.h from USNO tables (network, once)
python3 firmware/tools/gen_fixtures.py                   # test/gen/fixtures.h from relay + sim fixtures
```

Mockups: `assets/mockups/v2/raw/` (64x32, one PNG per page, `_dim` = the dim half of a pulse), LED previews in
`v2/led/`, old-vs-new and squint sheets in `v2/compare/`. Glyph rows in `fonts_gen` are 16-bit (B16 is 10 px wide).

### Screens and pages

A screen declares a page count (`ScreenDef::pageCount`). The pages split its dwell evenly, at least 4 s each (so a
screen stays `max(dwell, pages x 4 s)`); "show now" and every new turn start at page 1. Two pages: weather_now,
sun_moon, night_sky, bands, space; severe has two per active alert (up to 3 alerts). The test screen is the hardware
test card (4 pages). Text that depends on data is measured: it falls back to a fixed short form (for example
`DARK TIL 5:41A` to `UNTIL 5:41A`, `AURORA HIGH` to `AURORA HI`, a 3-digit wind drops `MPH`, the NWS abbreviation
table), and as a last resort drops whole glyphs; it never overflows or clips mid-glyph. The native tests run
`check_bold.py`'s rule and an edge check over every rendered frame. `display.clockStyle` picks the callsign clock
(default) or `clock_big`. `wsjtx.compactDecodes` swaps the decodes callsign view for the v1 four-line view in S5
(opt-in, exempt from the bold and edge checks).

The system screens are v2 designs too (v2.py `wifi_setup`, `wifi_failed`, `no_wifi`, `safe_mode`, `updating`): WiFi
setup pages between "ON A PHONE / JOIN WIFI" and the AP name split over two rows, every 4 s (with "WIFI FAILED /
CHECK THE / PASSWORD" first when the saved network has never connected); after 60 s without WiFi a 4 s
"NO WIFI / RETRYING / DOWN 5 MIN" notice replaces the rotation once a minute.

## Flash over USB

Plug the 5 V supply into **POWER** and the Mac into **USB**.

```sh
pio run -e dev -t upload       # app (bootloader + partition table + app0)
pio device monitor             # 115200 baud; h = help
```

If the upload cannot find the chip: hold **BOOT**, tap **RESET**, release **BOOT**, upload again, then tap RESET.
`upload` does not erase the whole flash, so saved WiFi (NVS) and settings (LittleFS) survive a reflash.
There is **no `uploadfs` step**: the setup page is inside the app image. Never run `buildfs` / `uploadfs` on a
board that has settings: it would replace the whole LittleFS partition and wipe them.

One-shot serial commands from scripts (opens, sends, reads, and always closes the port, so a reset can never wedge
USB serial on the Mac): `tools/.venv/bin/python firmware/tools/serial_cmd.py s`.

### Partitions (`partitions_32mb.csv`, identical rows to the Bills Board)

| name | offset | size | use |
|---|---|---|---|
| nvs | 0x9000 | 20 KB | WiFi credentials, OTA bookkeeping (namespaces `sb`, `ota`) |
| otadata | 0xE000 | 8 KB | which app slot boots, rollback state |
| app0 / app1 | 0x10000 / 0x810000 | 8 MB each | the two OTA slots (an update writes the other one) |
| coredump | 0x1010000 | 64 KB | crash dump |
| storage | 0x1020000 | ~15.9 MB | LittleFS: `/settings.json` (+ later feed caches); formatted on first boot, never imaged |

The table can never change over the air, so get it right on the first USB flash (it is already final). NVS and
otadata keep the same offsets forever so WiFi and settings survive every later reflash.

## Serial commands

`h` help, `s` status (includes one feeds line: relay URL, polls, failures, each feed's age and last error, plus the `mem:` and `self-heal:` lines), `S` health (heap, crash and self-heal counters), `d` demo on/off, `t` test card (each press: next page, then off), `w` full-white calibration,
`+` / `-` brightness (never above the cap), `c` cap and levels, `x` back to normal, `i` I2C scan + RTC,
`v` version / partition / OTA state, `u` + Enter check for an update (`u!` forces), `W` forget WiFi,
`R` reboot, `p` restart the display now (refused during an OTA download; prints rebuilt / in place, dark time and
time with redraw), `I <n>` + Enter n display restarts back to back (default 100, max 500; prints free heap, DMA heap
and largest DMA block before and after, so a leak shows as a drop), `k` panel health check now (`ok`, or the first
thing that is off). `s` also prints a `panel:` line with the restart counters and the latest health result.
Dev builds only: `P` panic reset, `H` hang the loop 40 s (watchdog test), `K` take the OE pin away from LCD_CAM
(dark panel; the health check restarts it within about 2 s), `J` turn the FM6126A output off (dark panel; only the
5-minute timer or `p` restores it).

## How it behaves

- **WiFi**: no saved network = open AP **W2MXL-BOARD** with a captive portal; it stays open until it is used.
  **New networks** (`core/new_wifi.*`): a saved network is "verified" once it has connected (NVS `sb`/`okssid`, the
  `verified=` field of serial `s`). An unverified one (mistyped password, 5 GHz-only network) gets 2 min from boot
  (`NEW_WIFI_GIVEUP_MS`), then the portal opens again with the network still saved, the page password and every
  setting kept; the portal page then starts with a note (check the password, 2.4 GHz only) and the panel adds a first
  page WIFI FAILED / CHECK THE / PASSWORD (amber bar) before the two WIFI SETUP pages, 4 s each. A network saved in
  the portal that fails to connect also keeps the portal open with that page. The portal for a saved network closes
  after 5 min with no device joined to W2MXL-BOARD (`NEW_WIFI_PORTAL_IDLE_MS`), or 15 min after it opened
  (`NEW_WIFI_PORTAL_MAX_MS`), and the saved network is tried again for 2 min: attempt, portal, attempt, ... until it
  connects. A verified network never reopens the portal. WiFiManager's wait after a portal save is capped at 20 s
  (`WIFI_SAVE_CONNECT_TIMEOUT_S`; it runs on the loop task, under the 30 s watchdog). Outages of a verified network:
  reconnect every 30 s, restart after 15 min down; when WiFi returns, `netConnectCount()` changes so pollers reset
  backoff and poll at once. **BOOT held 5 s** forgets WiFi and clears the page password (every other setting stays):
  from 1 s the panel counts down (HOLD TO / RESET WIFI / N SECONDS), then shows RESETTING for 1.5 s; letting go early
  cancels. **BOOT pressed briefly** (under 1 s) shows the setup page address again, 400 ms after the release (the
  double-press window). **BOOT pressed twice** (the second press starting less than 400 ms after the first is let go)
  pins the screen on the panel (`Rotation::pin`): PINNED / SCREEN / FOR 1 HOUR for 2 s, then that screen alone, a new
  turn each dwell; alerts still interrupt and it comes back. It ends on the next double press (UNPINNED / BACK TO THE /
  ROTATION), after 60 min, or when the screen has nothing to show. With an alert up, the
  playlist screen behind it is pinned. Ignored during the greeting, demo mode, the test card and the system overlays.
- **Three quick power-cycles** (`core/quick_power.*`): a power-on boot that stays on 2-10 s counts (NVS `sb`/`qpc`,
  written at 2 s and cleared at 10 s); any other reset (OTA or self-heal restart, crash, brownout, reset button)
  clears the count. The third power-on in a row shows WIFI RESET / POWERED ON / 3 TIMES for 3 s, forgets the saved
  WiFi (`netEraseAndReboot`, as BOOT held) and restarts into the portal. The page password is **kept** (unlike BOOT
  held): power cuts can happen by accident and must not remove it; BOOT held still clears it.
- **Address screen**: once WiFi first connects after power-on (after the greeting; not after a self-heal restart) the
  panel shows SETUP PAGE / <NAME> / .LOCAL, then IP ADDRESS / <ip>, 5 s each. Alerts come first.
- **Setup page**: `http://<hostname>.local/` (default `w2mxl.local`) once on the home network. Not served while the
  portal is open (the portal owns port 80 then). Optional page password = HTTP Basic auth, user `admin`.
- **Clock**: the RTC sets the time at boot if its time is valid; NTP takes over and writes the RTC after each sync.
  No RTC (or a dead battery) is harmless: the clock shows `--:--` until NTP.
- **Settings**: `/settings.json` on LittleFS. A file that is not JSON is kept as `/settings.bad.json` and defaults
  are used; a bad single key falls back to its default. Saves go to `/settings.tmp`, then rename; if only
  `/settings.tmp` exists at boot (power cut mid-save), it is loaded and saved back.
- **Feeds**: a FreeRTOS task on core 0 (`hal/fetch.cpp`) polls the relay (`SB_RELAY_BASE` in `config.h`) one feed at
  a time over HTTPS with the core CA bundle (never insecure), each GET under the 75 s block guard. Poll rates follow
  the relay's `poll` (never below 5 min for weather/space, 1 min for alerts, 10 min for bands); failures back off
  10/20/40/60 s; WiFi returning polls everything at once. Old data is kept with its age; a screen drops out when its
  data is older than 2 h (weather), 15 min (alerts), 6 h (bands) or 1 h (space). The loop task and the fetch task
  share `app.data` / `app.settings` under one recursive mutex (`DataLock`).
- **Alert screens** (CALLING YOU, LOGGED, watched spots, net soon, milestone) interrupt the rotation when they newly
  come on; ON AIR stays up while WSJT-X transmits. The interrupted screen then resumes with the time it had left.
  Severe weather and space weather interrupt once per new or raised notice (a new NWS warning or watch, a watch or
  warning raised in severity, a higher whole Kp or flare class) and are otherwise ordinary rotation screens while the
  notice lasts. NWS advisories and statements never interrupt; `location.nwsLevel` limits what the screen shows.
  An alert present when the greeting ends interrupts right after it; the setup page address waits for any interrupt.
- **Rotation order** (2026-12-20): the playlist goes through the Screens tab's five groups in order (Station, Weather
  and sky, Radio conditions, On the air (WSJT-X), Spots and events), each group in Dad's order; the arrows on the
  page move a screen within its group (`screenGroup`, `docs/ARCHITECTURE.md` "Screen groups").
- **Brightness** (`core/brightness.*`, `App::brightnessTarget`): follows the sun at the station (`display.brightDay`
  / `brightNight`, never above the cap): the day level while the sun is above -0.833 deg (sunrise / sunset), the night
  level once it is 6 deg below (end of civil twilight), linear in the sun's altitude in between (about 30 min at mid
  latitudes), the same in the morning. No location: night level 18:00-06:00 local. No clock: day level. The rotation
  is the same day and night (settings v4 removed the quiet hours: clock only, `display.quietAlerts`).
- **Silent hours** (`alerts.silentStart`..`silentEnd` in `station.tz`, may cross midnight, default 22:00-07:00; the
  same time twice = off): no chimes. Screens and alerts are not affected. Settings v4 migrated the quiet hours:
  `quietStart` / `quietEnd` became the silent hours; `quietAlerts` `chime` = silent hours off (end = start), `show` /
  `mute` = on. Old backups and pages posting those keys are folded the same way.
- **Text color** (`display.theme` amber / green / white): every text that is amber by default and is not an alert
  level: the call sign (clock, greeting, safe mode), the frequency (ON AIR, POTA, DX, nets and their alert versions),
  SET on sun and moon, QSOS on the logbook, the compact decodes header, custom text and LICENSED. Alert and meaning
  colors stay.
- **Custom text** (`custom_text`, ambient, on by default, skipped without text): `display.customText` (up to 5 lines,
  64 characters) one at a time on one B8 row, upper case, `&` -> AND, other characters B8 lacks left out. A line that
  fits is still for 4 s; a longer one holds 1.5 s, scrolls at `display.scrollSpeed` x 4 px/s (1-5, settings v3
  halved the old 1-10 scale) and holds 1.5 s. The screen stays for one pass of every line (`ScreenDef::minMs`).
- **License anniversary** (`anniversary`): on the month and day of `station.licensedDate` (local date; 29 Feb -> 28 Feb
  in other years) when the years licensed are a multiple of 5 and at least 50. Ambient tier with
  `ScreenDef::alertNow`: once that day it interrupts like an alert for its dwell (pulsing bar, milestone chime), the
  year kept in `/logbook.json` (`anniversaryShown`) so a restart does not repeat it; then it is in the rotation until
  midnight.
- **WSJT-X**: listens on 224.0.0.1:2237 (or unicast) per the WSJT-X tab; see `docs/ARCHITECTURE.md` section 9.
- **My station today** (`today`, ambient, on by default; 2026-12-20): QSOs WSJT-X logged since local midnight and the
  last call (kept in `/logbook.json`), then the stations heard on the current band in the last 15 minutes and the
  farthest of them by grid square (runtime only). Skipped while there is neither.
- **OTA**: manifest from the relay (`/v1/firmware/<channel>.json`) first; on any non-2xx or a bad body it falls back
  to `https://github.com/RobP614/shack-board/releases/download/channels/<channel>.json`. Nightly from
  03:00 + random 0-45 min in `station.tz`, retries until 04:30; owner update-now switch checked every 5 min
  (`.github/workflows/update-now.yml`). A new image must draw a screen and get one good relay poll (a feed, or the
  relay's manifest) within 20 min or it rolls back; a version is given up after 3 installs that never validated.
- **Crash guard**: 3 abnormal resets in 10 min = safe mode (safe-mode screen; WiFi, setup page and OTA keep running);
  normal again after 30 min without a crash.
- **Self-heal** (`core/self_heal.*`): WiFi up but every relay poll failing for 15 min, or the largest free
  internal-RAM block under 20 KB for 10 min, restarts the board cleanly (logbook saved first; a software reset,
  never counted as a crash). At most one restart per reason per hour, kept in RTC memory across the restart, so a
  relay that is really down cannot cause a loop. Never during an update download, a pending-verify image or the
  WiFi portal. The next boot logs `previous restart: self-heal (...)`.
- **Panel self-heal** (`core/panel_reinit.*`, `hal/panel_heal.*`, `hal/display.*`; from the Bills Board): the
  panel has gone dark while the controller kept running (cause not found). Every 5 min the display is restarted:
  the panel object is deleted and rebuilt (FM6126A init, LCD_CAM and GDMA setup, frame buffers), the brightness is
  restored and the last frame redrawn; the panel is dark for about 15 ms. If internal DMA RAM is low (under 48 KB
  free or no 16 KB block), it restarts in place without freeing or allocating anything. A register check runs every
  second (LCD_CAM clock on, out of reset and running; every HUB75 pin routed to its LCD signal); two failures in a
  row restart the display at once, at most once a minute. The timer waits for the power-on greeting to end. Neither
  runs during an OTA download or in safe mode. One test restart runs at boot, before a new image can validate, so a
  rebuild that crashes rolls the update back. Counters and the latest check result are in `/api/status` as `panel`.
- **Memory** (`hal/memory.*`): mbedTLS (its 16 KB record buffers) and every ArduinoJson document allocate from PSRAM;
  the App and the shown frame live in PSRAM too. Internal RAM is left to WiFi, lwIP and task stacks. `s` / `S`
  print a `mem:` line (internal free, largest block, low-water mark, PSRAM, TLS allocation counters); it is also
  logged every 10 min and with every failed relay poll, and is in `/api/status` as `heap`.
- **Watchdog**: 30 s task watchdog; long network calls in the OTA and fetch tasks step off it under a 75 s
  supervised limit.

## First light checklist (Friday)

Everything below is **UNVERIFIED** on the P3 panel and this exact board until checked.

1. `pio run -e dev -t upload`, then `pio device monitor`. The banner should show 32 MB flash,
   16 MB PSRAM, and no "display init failed".
2. **Driver chip** (`src/hal/display.cpp`, FM6126A): if the panel stays dark or shows noise, try
   `HUB75_I2S_CFG::SHIFTREG`, then `ICN2038S`.
3. **Color order**: press `t` (test card page 1). The bottom color bars must read RED, GREEN, BLUE, WHITE, AMBER, YELLOW, TEAL, NAVY
   from the left. Swapped colors = swap the R/G/B pins in `include/pins.h`.
4. **Row addressing / scan**: in the test pattern, the green corner mark must be top-left, the blue one top-right,
   and the text rows must not be doubled or interleaved. Doubled rows = wrong scan or driver.
5. **Orientation**: upside down = set `ROTATE_180 = true` in `include/config.h`.
6. **Fonts and strokes** (`docs/LEGIBILITY.md` section 9): on test card page 1 compare the 1PX and 2PX shapes.
   Press `t` again for page 2: "RISE 12%" in B8 (bold, what every screen uses), F5, S5 and F3 (the 1-px fonts);
   page 3: GOOD / FAIR / POOR in their colors; page 4: the confusable glyphs `R A K 8 B`, `0 O D Q 5 S`, TEAL and GRAY.
   Read each from the chair at 60 and 100 cm, at day brightness and at night level 38 (`-` to dim). Note which S5 line
   is readable: it decides whether the Phase 3 compact decodes view is a safe offer. A fifth `t` turns the card off.
7. **Brightness cap 90**: `w` for full white, then `+` / `-`; only raise `BRIGHTNESS_CAP` with a USB meter
   reading (panel max 2.5 A) or a comfort check. Night level defaults to 38.
8. **RTC**: press `i`. Expect `0x51` in the I2C scan (PCF85063A on SDA 47 / SCL 48) and `rtc=PCF85063A`.
   After NTP syncs, `i` should say `(valid)`; power-cycle with WiFi off and the clock should come back from the RTC.
9. **WiFi portal**: join W2MXL-BOARD from a phone, pick the network; the board reboots onto it. Then open
   `http://w2mxl.local/`, save the Station tab, and watch the preview follow the panel.
10. **BOOT 5 s** reopens the portal. **Settings survive** a reboot (`R`) and a reflash.
11. **Relay over TLS** (needs the relay deployed): set the grid square, then press `s`. The feeds line should show
    `polls` rising, `fails=0` and `wx=ok`, `bands=ok`, `space=ok` within a minute. `fails` rising with `-1` errors =
    TLS / CA bundle or DNS problem; `404` = wrong `SB_RELAY_BASE`. The setup page status line shows the same ages.
12. **Weather screens**: weather_now, forecast, sun_moon and night_sky show up in the rotation, each two-page one
    flipping halfway through its dwell; check sunrise and sunset against a published table for the location (they
    should agree within a minute). The bands bar shows a sun by day and a moon after sunset.

## WSJT-X check (Christmas, at Dad's PC)

Nothing below has met a real WSJT-X yet; the parser was written from NetworkMessage.hpp and tested against
datagrams built from it.

1. **Capture first** (no radio needed): on the PC, `python wsjtx_capture.py --show` (plain Python 3, copy
   `wsjtx_capture.py` and `wsjtx_proto.py`). In WSJT-X: File > Settings > Reporting, UDP Server `224.0.0.1`, port
   `2237`, tick the LAN adapter (and loopback) under Outgoing interfaces, TTL 1. Expect a Heartbeat and a Status
   within 15 s. Then: change band and mode, a few RX periods, Enable Tx / Halt Tx on one CQ, log a QSO if one
   happens, File > Exit. Save the `.jsonl` into `firmware/test/captures/` and run `gen_wsjtx_captures.py` and
   `pio test -e native -f test_wsjtx`.
2. **Board**: the WSJT-X tab's "Right now" should say Hearing WSJT-X: Yes, with mode and band, within 15 s. Not
   heard: check the Outgoing interfaces tick (the most likely miss), the PC and board on the same network / VLAN,
   and that the router does not block multicast; else switch both to "Straight to this board" (unicast) and type
   the board's address in WSJT-X.
3. **JTAlert / GridTracker** keep working when they listen on 224.0.0.1:2237 too.
4. **On the air**: ON AIR comes up with the first transmission (frequency, FT8 / band pages), the banner pulses for
   10 s, and it holds for the whole QSO: bright red while transmitting, 35 % red while receiving between
   transmissions. A station answering does not bring up CALLING YOU (he transmitted in the last 3 min); logging the
   QSO shows LOGGED for 6 s over ON AIR, which comes back while Enable TX stays on. A station calling him when no
   WSJT-X has transmitted for 3 min shows CALLING YOU for 10 s (chime off by default, `alerts.chimeCalling`). After Halt Tx (or Enable TX off) the rotation
   resumes within 35 s (at once for Enable TX off). The decodes screen joins the rotation while WSJT-X runs.
   **Ask Dad whether the hold feels right**: the 35 % receive banner readable but clearly "not transmitting", and
   ON AIR not lingering too long after a QSO (`WSJTX_ONAIR_HOLD_MS` = 35 s in `core/wsjtx.h`).
5. Serial `s` prints the listener (`wsjtx: 224.0.0.1:2237 received=N dropped=0 oversize=0`) and the state JSON.

## Before giving the board

Dad's board must leave with a tagged stable build and no bench settings, so that it starts in its Wi-Fi setup
network at his house.

1. **Tag a stable release**: a plain `vX.Y.Z` tag (no `-beta`), after the same build has run on the bench board as a
   beta. Wait for the release workflow to finish, so `stable.json` points at it and later updates follow on.
2. **Flash the gift env from that tag** in a clean worktree (`git worktree add ../sb-gift vX.Y.Z`), with the version
   set to the tag: `cd firmware && SB_VERSION=X.Y.Z pio run -e gift -t upload`. Not `dev`: the dev env is on the
   beta channel and has the fault-injection serial commands.
3. **Check it**: serial `v` (or the System tab) shows version `X.Y.Z` and the stable channel.
4. **Factory reset**: on the setup page, System tab, Factory reset: type `RESET` and press "Erase everything and
   restart". This erases the settings, the logbook count, the page password and the saved Wi-Fi. (Holding BOOT for
   5 s is not enough: it clears only the Wi-Fi and the page password.)
5. **Confirm** the panel shows WIFI SETUP / JOIN WIFI W2MXL-BOARD, then unplug it. Do not let it join another
   network before it is set up at Dad's.

## What we reused from the Bills Board, and what changed

Copied and adapted (no cross-repo imports):

- **Platform and board**: same pioarduino platform, board JSON, library versions (HUB75-DMA 3.1.3, ArduinoJson
  7.4.2, WiFiManager 2.0.17), the same 32 MB partition table, `tools/version.py` (`SB_VERSION`,
  `SB_FAIL_VALIDATION`), and both GitHub workflows (envs `dev` / `gift` instead of `dev` / `mom`).
- **Display**: `display.*` unchanged in substance (FM6126A, double buffer, cap 90, ROTATE_180), pin map from the
  same Waveshare demo. Night level 38. The panel self-heal (Bills commit 092ef8e) is the same code, with these
  differences: the scheduling runs from `hal/panel_heal.*` instead of `main.cpp`; no automatic restarts in safe mode;
  one test restart at boot; the kept last frame is in PSRAM; serial `p` instead of Bills' `i` (here the I2C scan).
- **WiFi**: `net.*` portal flow, verified-SSID guard, BOOT 5 s reset and `WifiRecovery` rules unchanged; SSID
  W2MXL-BOARD, NVS namespace `sb`, hostname from settings. NTP moved into `timekeeper.*` (with the RTC). Changed:
  the portal for a never-verified network opens after 2 min (Bills: 3 min) and, unlike Bills, closes again when
  nobody uses it so the saved network is retried (`core/new_wifi.*`).
- **Watchdog, block guard, crash guard / safe mode, semver, OTA policy and `ota.*`**: same logic and constants.
- **Frame + fonts pipeline** and golden-frame tests generated from the Python mockups, as in Bills.
- **Serial commands** and the `serial_cmd.py` close-the-port rule.

Changed or new:

- **Relay**: `shack-relay` (this repo's `relay/`) with feed paths per ARCHITECTURE section 7. "One good poll" for
  the OTA rollback gate is one good relay poll; manifests come from the relay first, the GitHub "channels" release
  as fallback. Game/kickoff guards removed.
- **Nightly OTA window follows `station.tz`** (a POSIX rule evaluated in core) instead of hard-coded Eastern time.
- **Settings**: new. One JSON file on LittleFS, generated from `webdev/schema.json`, with validation, migration,
  unknown keys kept, secrets masked, all-or-nothing POST.
- **Web server**: new. The built-in Arduino `WebServer` (synchronous, driven from the loop task, no extra library)
  serving the embedded setup page plus `core/api.cpp`; mDNS `<hostname>.local`. It runs under the same data lock as
  the fetch task.
- **Deviation from SPEC section 8** ("served from LittleFS"): the setup page lives in the app image (gzipped at
  build time), so every OTA update also updates it, and LittleFS holds only settings, which therefore survive any
  reflash or update. The simulator still serves `firmware/data/` from disk for a fast edit-reload loop.
- **RTC**: new (PCF85063A behind `RtcChip`; Bills had no RTC).
- **Core layer is fully portable** and also runs in the Mac simulator, so the API and screens are identical on both.
- **Health**: Bills' soak statistics left out; the feeds line in `s` has the poll and failure counters.
- **Screens**: registry + rotation + demo with a fake clock (Bills chose screens from game state).
