# W2MXL Shack Board firmware

PlatformIO project (Arduino framework, pioarduino platform) for the Waveshare ESP32-S3-RGB-Matrix
(N32R16: 32 MB flash, 16 MB PSRAM) driving the 64x32 P3 HUB75 panel. Phase 1: panel, WiFi setup portal,
NTP + RTC clock, settings on LittleFS, the setup page and its API, OTA skeleton, crash guard, and the
clock / boot / test-pattern screens. The source of truth is `docs/SPEC.md` and `docs/ARCHITECTURE.md`.

```
include/        config.h (every tunable), pins.h (HUB75 + I2C pin map)
src/core/       portable C++17: no Arduino headers. Settings, time zones, screens, rotation, demo, the HTTP API,
                OTA decisions, crash guard. Built by the firmware, the native tests AND the Mac simulator.
src/hal/        ESP32-only glue: display, net (WiFi), rtc + timekeeper, storage (LittleFS), web, ota, watchdog, health
src/main.cpp    setup()/loop() and the serial commands
data/           the setup web app (compiled into the app image at build time; owned by the web side, see webdev/)
webdev/         schema.json (the ONE settings schema), mock API, frames.json (preview frames from the simulator)
sim/            Mac simulator (plain Makefile, clang)
test/           native Unity tests (+ generated golden frames / tz cases in test/gen)
tools/          version.py, gen_schema.py (+ pre-script), gen_fonts.py, gen_expected.py, gen_tz_cases.py, serial_cmd.py
```

## Build, test, simulate

```sh
cd firmware
pio run -e dev                 # bench board: beta channel, dev tools (serial P / H fault injection)
pio run -e gift                # Dad's board: stable channel, no dev tools
pio run -e demo                # like dev, boots straight into demo mode
pio test -e native             # host tests (golden frames, settings, time zones, API, OTA policy, ...)

cd sim && make run             # simulator: http://localhost:8064 (setup page + full API + live preview)
./sb-sim --ansi                # also draws the panel in the terminal
make frames                    # rewrite ../webdev/frames.json (commit it when screens change)
```

Every build also runs `tools/gen_webassets.py`: it gzips each file in `data/` into `src/hal/webassets_gen.*`
(gitignored; rewritten only when `data/` changes, and checked byte-for-byte against `data/` after every run).
`python3 tools/gen_webassets.py --check` exits 1 if the generated files are stale.

Every build runs `tools/gen_schema.py` first: it turns `webdev/schema.json` into `src/core/schema_gen.*` (the
validation table and the `/api/schema` payload). Change settings in schema.json, never in C++.

Golden frames and font tables are generated from the Python mockup code in `tools/mockups/` (needs Pillow:
`python3 -m venv tools/.venv && tools/.venv/bin/pip install -r tools/requirements.txt` at the repo root):

```sh
tools/.venv/bin/python firmware/tools/gen_fonts.py       # src/core/fonts_gen.* from fonts.py + ham.py overrides
tools/.venv/bin/python firmware/tools/gen_expected.py    # test/gen/expected_frames.h from the mockups
python3 firmware/tools/gen_tz_cases.py                   # test/gen/tz_cases.h from the Mac's tz database
```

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

`h` help, `s` status, `S` health, `d` demo on/off, `t` test pattern on/off, `w` full-white calibration,
`+` / `-` brightness (never above the cap), `c` cap and levels, `x` back to normal, `i` I2C scan + RTC,
`v` version / partition / OTA state, `u` + Enter check for an update (`u!` forces), `W` forget WiFi,
`R` reboot. Dev builds only: `P` panic reset, `H` hang the loop 40 s (watchdog test).

## How it behaves

- **WiFi**: no saved network = open AP **W2MXL-BOARD** with a captive portal. A saved network that never connected
  reopens the portal after 3 min (wrong password). Outages: reconnect every 30 s, restart after 15 min down; when
  WiFi returns, `netConnectCount()` changes so pollers reset backoff and poll at once. **BOOT held 5 s** forgets WiFi.
- **Setup page**: `http://<hostname>.local/` (default `w2mxl.local`) once on the home network. Not served while the
  portal is open (the portal owns port 80 then). Optional page password = HTTP Basic auth, user `admin`.
- **Clock**: the RTC sets the time at boot if its time is valid; NTP takes over and writes the RTC after each sync.
  No RTC (or a dead battery) is harmless: the clock shows `--:--` until NTP.
- **Settings**: `/settings.json` on LittleFS. A file that is not JSON is kept as `/settings.bad.json` and defaults
  are used; a bad single key falls back to its default. Saves go to `/settings.tmp`, then rename; if only
  `/settings.tmp` exists at boot (power cut mid-save), it is loaded and saved back.
- **OTA**: manifest `https://github.com/RobP614/shack-board/releases/download/channels/<channel>.json`. Nightly from
  03:00 + random 0-45 min in `station.tz`, retries until 04:30; owner update-now switch checked every 5 min
  (`.github/workflows/update-now.yml`). A new image must draw a screen and get one good manifest poll within 20 min
  or it rolls back; a version is given up after 3 installs that never validated.
- **Crash guard**: 3 abnormal resets in 10 min = safe mode (safe-mode screen; WiFi, setup page and OTA keep running);
  normal again after 30 min without a crash.
- **Watchdog**: 30 s task watchdog; long network calls in the OTA task step off it under a 75 s supervised limit.

## First light checklist (Friday)

Everything below is **UNVERIFIED** on the P3 panel and this exact board until checked.

1. `pio run -e dev -t upload`, then `pio device monitor`. The banner should show 32 MB flash,
   16 MB PSRAM, and no "display init failed".
2. **Driver chip** (`src/hal/display.cpp`, FM6126A): if the panel stays dark or shows noise, try
   `HUB75_I2S_CFG::SHIFTREG`, then `ICN2038S`.
3. **Color order**: press `t`. The bottom color bars must read RED, GREEN, BLUE, WHITE, AMBER, YELLOW, TEAL, NAVY
   from the left. Swapped colors = swap the R/G/B pins in `include/pins.h`.
4. **Row addressing / scan**: in the test pattern, the green corner mark must be top-left, the blue one top-right,
   and the text rows must not be doubled or interleaved. Doubled rows = wrong scan or driver.
5. **Orientation**: upside down = set `ROTATE_180 = true` in `include/config.h`.
6. **Strokes**: compare the 1PX and 2PX shapes and "2ND AND 7" vs "2ND & 7" at desk distance (decides whether
   single-pixel strokes are readable on the 3 mm pitch).
7. **Brightness cap 90**: `w` for full white, then `+` / `-`; only raise `BRIGHTNESS_CAP` with a USB meter
   reading (panel max 2.5 A) or a comfort check. Night level defaults to 38.
8. **RTC**: press `i`. Expect `0x51` in the I2C scan (PCF85063A on SDA 47 / SCL 48) and `rtc=PCF85063A`.
   After NTP syncs, `i` should say `(valid)`; power-cycle with WiFi off and the clock should come back from the RTC.
9. **WiFi portal**: join W2MXL-BOARD from a phone, pick the network; the board reboots onto it. Then open
   `http://w2mxl.local/`, save the Station tab, and watch the preview follow the panel.
10. **BOOT 5 s** reopens the portal. **Settings survive** a reboot (`R`) and a reflash.

## What we reused from the Bills Board, and what changed

Copied and adapted (no cross-repo imports):

- **Platform and board**: same pioarduino platform, board JSON, library versions (HUB75-DMA 3.1.3, ArduinoJson
  7.4.2, WiFiManager 2.0.17), the same 32 MB partition table, `tools/version.py` (`SB_VERSION`,
  `SB_FAIL_VALIDATION`), and both GitHub workflows (envs `dev` / `gift` instead of `dev` / `mom`).
- **Display**: `display.*` unchanged in substance (FM6126A, double buffer, cap 90, ROTATE_180), pin map from the
  same Waveshare demo. Night level 38.
- **WiFi**: `net.*` portal flow, verified-SSID guard, BOOT 5 s reset and `WifiRecovery` rules unchanged; SSID
  W2MXL-BOARD, NVS namespace `sb`, hostname from settings. NTP moved into `timekeeper.*` (with the RTC).
- **Watchdog, block guard, crash guard / safe mode, semver, OTA policy and `ota.*`**: same logic and constants.
- **Frame + fonts pipeline** and golden-frame tests generated from the Python mockups, as in Bills.
- **Serial commands** and the `serial_cmd.py` close-the-port rule.

Changed or new:

- **No relay yet**: "one good poll" for the OTA rollback gate is one good manifest fetch; the board fetches
  manifests straight from the GitHub "channels" release. Game/kickoff guards removed.
- **Nightly OTA window follows `station.tz`** (a POSIX rule evaluated in core) instead of hard-coded Eastern time.
- **Settings**: new. One JSON file on LittleFS, generated from `webdev/schema.json`, with validation, migration,
  unknown keys kept, secrets masked, all-or-nothing POST.
- **Web server**: new. The built-in Arduino `WebServer` (synchronous, driven from the loop task, so no locking and no
  extra library) serving the embedded setup page plus `core/api.cpp`; mDNS `<hostname>.local`.
- **Deviation from SPEC section 8** ("served from LittleFS"): the setup page lives in the app image (gzipped at
  build time), so every OTA update also updates it, and LittleFS holds only settings, which therefore survive any
  reflash or update. The simulator still serves `firmware/data/` from disk for a fast edit-reload loop.
- **RTC**: new (PCF85063A behind `RtcChip`; Bills had no RTC).
- **Core layer is fully portable** and also runs in the Mac simulator, so the API and screens are identical on both.
- **Health**: Bills' soak statistics (relay counters) left out until there is a feed task.
- **Screens**: registry + rotation + demo with a fake clock (Bills chose screens from game state).
