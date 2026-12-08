# W2MXL Shack Board — Claude Code project brief

A 64×32 LED desk display for Rob's dad (Bob, **W2MXL**), an HF operator licensed since 1969
(WN2MXL → WA2MXL → W2MXL). It combines a shack clock, local weather, band conditions, live
WSJT-X status (ON AIR + FT8 decodes), spots, and a logbook milestone counter. It's a **gift**:
after first setup it must run for years with no fiddling. Dad configures everything himself from a
**web setup page served by the board** — no app, no account, no home server.

**Read `docs/SPEC.md` before writing code.** It is the source of truth for screens, settings,
data sources, the WSJT-X protocol, priorities and phases. Mockups in `assets/mockups/raw/` are
pixel-exact (1 px = 1 LED): match their layout, colors and fonts.

## Sister project
Rob already has a working sister project, the **Bills Board** (`~/Documents/Bills`, same controller,
P4 panel). Before writing new code, look at its `firmware/` and `relay/` and **reuse** what already
works there (panel driver setup + pin map, WiFi setup portal, NTP, brightness cap, OTA with
rollback, GitHub Actions build, Worker structure). Copy and adapt into this repo; don't import
across repos. If that folder isn't available, ask Rob for it rather than re-deriving pins.

## Repo layout
```
relay/              Cloudflare Worker (TypeScript, wrangler): internet feeds → small JSON for the board
firmware/           PlatformIO, Arduino framework, ESP32-S3 (Waveshare ESP32-S3-RGB-Matrix)
  data/             setup web app (HTML/CSS/JS) served from LittleFS
assets/mockups/     raw/ = true 64x32 PNG/GIF, led/ = 10x LED-dot previews
tools/mockups/      fonts.py, render.py, ham.py — Python that generated the mockups (port fonts/layouts)
docs/SPEC.md        full spec
```

## Hardware (in hand)
- Controller: **Waveshare ESP32-S3-RGB-Matrix** (ESP32-S3-WROOM-2, N32R16 = 32 MB flash, 16 MB PSRAM).
  Plugs onto the panel's HUB75 **data input** header. BOOT + RESET buttons, POWER + USB USB-C ports,
  speaker header (8 Ω speaker included), RTC chip, SHTC3 temp/humidity, IMU, mics, microSD.
- Panel: **Wonrabai P3 64×32** (board silkscreen P3-6432-2121-16S, i.e. Waveshare's P3 panel):
  192 × 96 mm, 3 mm pitch, **1/16 scan**, HUB75, 5 V / 2.5 A max (≤12 W), VH4 power header.
- Power: 5 V USB-C supply (iUniker 27 W, treat as 3 A at 5 V) → controller POWER port → panel via
  the controller's 5V/GND posts. 2.5 A panel max, so brightness caps are for comfort, not safety.
- Same pinout and scan as the Bills P4 panel, so the Bills pin map should work unchanged — verify.
- Dev setup: charger in POWER, Mac → USB port for flashing/serial.

## Ground rules
- Work in the phases in SPEC §11. **Finish a phase, show it working, then stop and wait for Rob.**
- Plan first for anything non-trivial; small reviewable commits; commit per working step.
- Every external feed is optional: if one fails, its screen drops out of rotation; nothing crashes;
  last good data is kept with an age stamp.
- Settings live in one JSON file on LittleFS; every setting in SPEC §7 is editable from the setup page.
  Validate input; never brick on a bad settings file (fall back to defaults and log it).
- **Secrets** (QRZ Logbook API key, optional page password) stay on the device. The board calls QRZ
  directly; the key never goes to the relay or the repo.
- No personal data in the repo beyond the callsigns above. Dad's grid square, ZIP and county are
  entered on the setup page, not hard-coded.
- No trademarked logos. Data sources are free public feeds: check each one's terms of use and rate
  limits before relying on it, note them in `docs/DATA_SOURCES.md`, and be polite (cache, back off).
- Rob is technical (Power BI, PowerApps, homelab, built the Bills board) but not a full-time embedded
  dev: explain flashing, partitions and networking steps briefly when they come up.

## Lessons from the Bills Board (learned the hard way; apply from the start)

### Get these right on the first USB flash (dad's board has no Mac attached)
- Partition table: copy Bills' 32 MB table (two 8 MB OTA slots, rollback on). Keep nvs/otadata at
  fixed offsets so saved WiFi and settings survive any later reflash. Don't redesign it.
- Build the **update-now switch together with the OTA skeleton** in Phase 1, even though the full
  pipeline is Phase 5. It's a manifest flag `now:true`, checked every 5 min, and it installs only
  a newer version, within the attempt limit and not while a new image is pending verify.
  Bills added it late, and until then the only way to update between nightly windows was USB.
- OTA validates only after a drawn screen plus one good relay poll within 20 min; otherwise it
  rolls back. Limit each version to 3 install attempts. Download only after a good poll.
- The nightly OTA window follows the `tz` setting. Bills hardcoded Eastern time.
- Before the gift goes out: tag a stable release and flash it with the gift env, not dev.

### Networking
- WiFi recovery is required: reconnect every 30 s, restart after 15 min down, and reset backoff
  and poll at once when WiFi returns. The first Bills build sat on "No Network" forever.
- Backoff caps at 60 s. Keep the last good data with an age stamp; never blank on a failed fetch.
- Upstream feeds lag and cache. Check how fresh data really is against the source before tuning
  poll rates (Bills' ESPN summary ran a play behind its scoreboard). Save real responses as
  fixtures and test against them.

### Hardware and display
- The pin map is from Waveshare's demo, which is the same controller as Bills. Even though the P3 panel is
  said to match the P4, check the driver chip init, color order and row addressing on first light
  before trusting the Bills panel config.
- Start at Bills' brightness cap (90/255), with night dimming to about 38. Raise it only after
  measuring current or getting a comfort check.
- Bold display style: nothing single-pixel, B8/B12 fonts, "AND" not "&", header bars at 35%.
- Watchdog: blocking network and flash calls step off the 30 s task watchdog and run under a 75 s
  supervised abort, so a slow TLS handshake can't cause a false reset.
- Crash guard: 3 abnormal resets in 10 min enters safe mode, which keeps polling and checking OTA,
  so a bad build can still be fixed over the air.

### Tooling and process
- Serial test scripts must close the port after each command. Holding it open across a reset
  killed USB serial on the Mac (the board itself was fine).
- Deploy the relay from a clean worktree at a tested commit, never from a working tree mid-edit.
- `gh workflow run` needs `-R <owner>/shack-board` when run from outside this repo.
- Sub-sessions get blocked on `wrangler deploy` and tag pushes. Hand Rob the command; don't work
  around the block.
- Two boards: the bench board gets `-beta.N` tags first (beta channel); plain `vX.Y.Z` promotes to stable.
- Cloudflare is on the Workers Paid plan ($5/mo): free-plan request and CPU limits don't apply.
