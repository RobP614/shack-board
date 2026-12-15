# Phase 5 plan: polish, updates over Wi-Fi, soak

Status: draft for Rob, 2026-12-14. Based on a read-only audit of the code against SPEC §5–§11.

## Where things stand

| Item | State | Left to do |
|---|---|---|
| Rotation tiers (§6) | Built and unit-tested | Check on hardware with real WSJT-X traffic |
| Stale data drops out | Built | — |
| Backup / restore | Built (includes QSO total) | — |
| Demo mode | Built | Add the new screens below |
| Crash guard, safe mode, Wi-Fi recovery, self-heal | Built | Prove safe mode on hardware (dev `P` command) |
| **Updates over Wi-Fi (OTA)** | Built and unit-tested, **never run end to end**: no tags, no release, no rollback test | Full bench run (below) |
| Quiet hours | Dims and mutes chimes only | Clock-only rotation; alert setting |
| Theme | Colours the call sign only | Apply to the primary text on every ambient screen |
| Custom text screen | Settings exist, hidden; no screen | Scrolling screen (B8, ≤ 20 px/s), unhide settings |
| "60 YEARS LICENSED" | Missing | One-time screen on the 2029 anniversary |
| BOOT double-press = pin screen | Missing | Pin until the next double-press or 1 hour |
| 3 quick power-cycles = Wi-Fi setup | Missing | Counter in RTC/NVS, cleared after 10 s of uptime |
| Family messages | Missing | Rob's decision |
| QRZ / LoTW count | Missing by design | Waits on which logbook Dad uses |

## Work, in order

| # | Work | Agent | Notes |
|---|---|---|---|
| 1 | OTA end-to-end on the bench board: tag `v0.2.0-beta.1` → release workflow → board installs it; `-bad` tag → board rolls back; update-now flag → installs within 5 min; then plain `v0.2.0` → stable | main session + Rob | Tag pushes and workflow runs are outward-facing: Rob approves each. Riskiest gap, so first. |
| 2 | Quiet hours: clock-only rotation + alert setting; theme on all ambient screens | Opus | Touches rotation and every screen; golden frames |
| 3 | Custom text screen + 60-years screen (designs in v2.py, legibility checks) | Opus | |
| 4 | BOOT double-press pin; 3-power-cycle Wi-Fi setup | Sonnet | Portable core + native tests |
| 5 | Setup page and manual updated for 2–4 | Sonnet | Plain-style rule |
| 6 | Flash, check with Rob, then tag the next beta and let OTA deliver it | main session | Proves OTA again with real changes |
| 7 | 72 h soak on the beta | main session | Log memory, feeds, restarts |
| 8 | Promote to stable; gift checklist (firmware/README) | main session + Rob | |

2–4 run in parallel in separate worktrees. Nothing here sends email or contacts anyone.

## Rob's decisions (2026-12-14)

- Family messages: not in Phase 5.
- Quiet hours: clock only, dimmed; alerts still show (dimmed) without a chime; a setting lets Dad change it.
- Theme: the main text colour on every screen follows the theme; alert colours stay.
- OTA test: the main session pushes the tags and runs the workflows, telling Rob before each one.

## OTA bench results (2026-12-14, bench board, beta channel)

- v0.2.0-beta.1: "Check for update now" → UPDATING → restarted on the new version in about 10 s; validated (screen + relay poll).
- v0.2.1-bad.1 (SB_FAIL_VALIDATION): installed at about 19:51, rolled back by itself to 0.2.0-beta.1 at 20:10:55 (20-minute gate).
- v0.2.2-beta.1 (Phase 5 features) with update-now `now:true`: installed by itself about 1 minute after the flag was set; all feeds OK. Flag set back to false.
