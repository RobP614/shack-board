# Claude Code starter prompt

Put this folder at `~/Documents/ShackBoard`, open Terminal there, run `claude`, and paste:

---

We're building the W2MXL Shack Board: a 64×32 LED desk display I'm giving my dad, an HF ham
(W2MXL, licensed 1969). Read `CLAUDE.md` and `docs/SPEC.md` first, then look at the mockups in
`assets/mockups/raw/` and the code in `tools/mockups/`. This is a sister project to my Bills Board in
`~/Documents/Bills`; read its `firmware/` and `relay/` too, because we're reusing what works there.

Today's goal is **Phase 1 only** (SPEC §11):

1. Initialize git here, add a `.gitignore`, first commit. Create a **public** GitHub repo
   `shack-board` with `gh` and push (public so OTA release files download without a token). If `gh`
   isn't logged in, give me the exact commands.
2. Scaffold `firmware/` (PlatformIO, ESP32-S3, Arduino) by porting the Bills Board base: panel
   driver + pin map, WiFi setup portal (SSID `W2MXL-BOARD`), NTP + RTC fallback, brightness, watchdog,
   OTA skeleton and partition table. Tell me what you reused and what you changed.
3. Implement the settings JSON on LittleFS with defaults and validation (SPEC §7), and the setup web
   app (SPEC §8) with the Station, Screens, Display and System tabs, the live 64×32 preview, and
   mDNS at `w2mxl.local`.
4. Port the fonts from `tools/mockups/` and build the **Clock** and **Boot** screens to match the
   mockups pixel for pixel. Add demo mode.
5. Flash my bench board (Waveshare ESP32-S3-RGB-Matrix + Wonrabai P3 64×32, power in POWER, Mac in
   USB). Show me serial output, then walk me through first WiFi setup and opening the setup page on
   my phone.

Before writing code, give me a short plan and list what you'll copy from the Bills repo. When Phase 1
works on the hardware, stop, summarize what's done and what's unverified, and wait for me before
Phase 2 (relay + weather).
