# W2MXL Shack Board

A 64×32 LED desk display for an HF ham shack: UTC/local clock, local weather and night sky, band
conditions, live WSJT-X ON AIR and FT8 decodes, POTA/DX spots, net and contest reminders, and a
logbook milestone counter. Configured from a setup page served by the board itself.

- `firmware/` – ESP32-S3 firmware + setup web app (PlatformIO)
- `relay/` – Cloudflare Worker `shack-relay` that trims public feeds into small JSON (`/v1/wx`, `/v1/alerts`,
  `/v1/bands`, `/v1/space`, `/v1/firmware/:channel.json`); dev, test and deploy steps in `relay/README.md`
- `assets/mockups/` – pixel-exact 64×32 screen mockups
- `tools/mockups/` – Python that renders the mockups (fonts + layouts)
- `docs/LEGIBILITY.md` – legibility rules and the proposed v2 screens (`tools/.venv/bin/python tools/mockups/v2.py` renders `assets/mockups/v2/`)
- `docs/SPEC.md` – full specification

Sister project of the Bills Board. Uses free public data (Open-Meteo, NWS, HamQSL/N0NBH, NOAA SWPC,
POTA, a DX cluster) and the QRZ Logbook API with the operator's own key. Terms, attribution and rate limits
per source: `docs/DATA_SOURCES.md`.
