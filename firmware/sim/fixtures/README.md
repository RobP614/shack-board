Hand-written relay payloads (docs/ARCHITECTURE.md section 7) for cases the relay's real fixtures
(`relay/test/fixtures/board/`) do not cover: the mockup inputs (full-path golden tests), nulls and missing fields,
`stale: true`, an active storm, a 503 body. The simulator's offline mode reads the relay's fixtures by default;
`sb-sim --fixtures firmware/sim/fixtures` uses these (file names `<feed>.json`, else `<feed>_*.json`).
