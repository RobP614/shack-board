# Phase 4 plan: logbook, spots, schedules, chimes

Status: approved by Rob 2026-12-13 with the decisions below. Research notes: feeds and speaker were checked
2026-12-13 against the providers' own pages and live responses.

## Rob's decisions (2026-12-13)

- **Logbook**: Dad's QRZ plan is unknown, so Phase 4 ships a counter that needs no account: he enters his
  current QSO total once (setup page), and the board adds 1 for each WSJT-X "QSO Logged". The count
  source is pluggable (`logbook.source`: manual / qrz / lotw); QRZ and LoTW come later, over the air, once
  Rob knows which one Dad uses. The QRZ notes below stay as the reference for that.
- **Contests**: small built-in list of major HF contests (dates from their rules) plus his own; the contest
  screen ships **off** by default.
- **POTA**: build now; Rob emails POTA (draft below).
- **Chimes on by default**: CALLING YOU, watched DX or POTA, net in 5 min, severe weather, milestones.

## What gets built

| Piece | Where the data comes from | Screen(s) | Tier |
|---|---|---|---|
| Logbook counter | starting total + WSJT-X QSO Logged events (QRZ / LoTW later) | Logbook (designed): total QSOs, "N TO 10K", confirmed, bar | 3 ambient |
| 10K milestone | same | MILESTONE celebration, once per milestone | 1 alert |
| POTA spots | relay `/v1/pota` <- api.pota.app (60 s TTL) | POTA (designed): park, activator, state, freq, mode | 2 live; watched call/park = 1 alert |
| DX spots | relay `/v1/dx` <- HamQTH v2 spots (60 s TTL, HF only, about 20 spots) | DX spot (new design): call, country, freq, mode, age | 2 live; watched call/DXCC = 1 alert |
| Nets | Dad enters them (name, day, time, freq, offset, tone) | Net reminder (new): next net + countdown; "NET IN 5 MIN" | 3 ambient; 5-min = 1 alert |
| Contests | built-in list of major contests, dates computed from their rules; Dad can add his own | Contest (new): next contest + countdown, then CONTEST LIVE | 3 ambient |
| Chimes | ES8311 codec + amp on the board (pins from Waveshare's own repo), tones made on the board | — | — |
| Setup tabs | — | Logbook, Spots, Nets and events; Alerts gains chime + volume | — |

Not in Phase 4: quiet hours, themes, OTA pipeline (Phase 5), custom text and 60-years screen (Phase 5).

## Feeds and terms (details go in docs/DATA_SOURCES.md)

- **QRZ Logbook**: subscriber-only. The logbook owner needs an **XML-level (or higher) QRZ subscription**.
  POST form to `https://logbook.qrz.com/api`, identifiable User-Agent required. Poll STATUS every 30-60 min;
  `FETCH` with `MAX:0` gives a count without downloading the log. Exact STATUS field names are not in QRZ's
  docs: capture one real response with Dad's key and save it (key removed) as a test fixture.
- **POTA**: `api.pota.app/spot/activator`, no auth. **No published terms or rate limit.** Relay polls once a
  minute with our identifying User-Agent. Suggest Rob emails POTA to ask (draft below).
- **HamQTH DX spots**: free, published terms: credit "Data provided by HamQTH.com", poll no faster than 15 s.
  Primary and only source (the alternatives have no terms). Last good spots kept with an age stamp.
- **WA7BNM Contest Calendar**: its terms forbid automated access without written permission, so Phase 4
  does **not** fetch it. A built-in rules list covers the major HF contests. If WA7BNM grants permission
  later, a `/v1/contests` feed can replace or extend the list.
- **Nets**: no usable public feed; user-entered as planned.

## Chimes

- ES8311 at I2C 0x18 (same bus as the RTC), I2S on GPIO 12/43/38/21, amp enable GPIO11 (active high).
  No conflict with the panel pins. Waveshare's demo runs audio and the panel together on this board.
- Amp off except while a chime plays (no hiss, no idle current). Short tones generated on the board.
- Default events: CALLING YOU, watched DX or POTA, net in 5 min, milestone, severe weather. Each one can be
  turned off. One volume setting. Default volume low. Quiet hours (Phase 5) will mute them.
- Needs the included speaker plugged into the controller's speaker header, and a listen test with Rob.

## Order and who does it

| # | Work | Agent | Depends on |
|---|---|---|---|
| 1 | Relay `/v1/pota` + `/v1/dx`, fixtures, tests, DATA_SOURCES | Sonnet | — |
| 2 | Settings schema + Logbook / Spots / Nets tabs, mock API, demo | Sonnet | — |
| 3 | Contest rules list + net schedule logic (pure core, tested against real dates) | Sonnet | — |
| 4 | New screen designs in v2.py (DX spot, net, contest, milestone), legibility checks | Opus | — |
| 5 | Board feeds + screens + rotation/alert wiring for POTA, DX, nets, contests | Opus | 1, 3, 4 |
| 6 | Logbook counter (starting total + WSJT-X logged QSOs, persisted; pluggable source) | Sonnet | 2 |
| 7 | Audio driver + chime player + chime settings; bench listen test | Opus | 2 |
| 8 | Review, flash bench board, show Rob, deploy relay | main session | all |

1-4 run in parallel. Each lands as its own commit with tests (native + relay + golden frames).

## Emails Rob may want to send (drafts; Claude does not send them)

**To POTA** (contact listed on docs.pota.app):
> Hi, I'm building a small LED desk display for my dad (W2MXL) that shows current POTA spots. A tiny
> Cloudflare relay fetches `api.pota.app/spot/activator` once a minute (cached; one or two displays total)
> with the User-Agent "shack-board (https://github.com/RobP614/shack-board)". Is that OK with you, and is
> there a rate or attribution you'd like? Thanks, Rob

**To WA7BNM** (bhorn@hornucopia.com), only if built-in contests aren't enough:
> Hi Bruce, I'm building a non-commercial LED desk display for my dad (W2MXL) that shows the next
> contest. Would you allow a small relay to fetch calendar.rss about four times a day (conditional GET,
> cached, one or two displays), showing "WA7BNM Contest Calendar" with a link on its setup page?
> Thanks, Rob
