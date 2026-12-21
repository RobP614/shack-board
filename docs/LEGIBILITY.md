# Legibility rules for the W2MXL Shack Board

Status: **approved 2026-12-08 and implemented in the firmware** for every screen that exists so far (clock,
clock_big, boot, weather_now, forecast, sun_moon, night_sky, severe, bands, space, and the test card). ON AIR,
decodes, CALLING YOU, POTA and logbook are designed in `tools/mockups/v2.py` and arrive with their phases. The
owner decisions are at the end; what the implementation added or changed is in "Implementation notes". Everything
was judged from pixel-exact mockups, LED previews and a defocus simulation, not yet on the panel: the hardware
test card (section 9) is the next check.

## Summary (one page)

**Viewer and panel.** Bob, 75, at a desk 60 to 100 cm from a 64x32 P3 panel (3 mm pitch, 192 x 96 mm).

**Main problems in the v1 screens**

1. Almost all text is the 3x5 font with 1-px strokes. On an LED matrix a 1-px stroke is a row of separate
   dots, not a line, and at 3x5 several glyphs differ by a single dot (R / K, 2 / Z, 5 / S, 0 / O / D).
   The bold checker finds 601 thin-stroke violations in the 13 v1 frames and none in v2.
2. Too much per screen: four or five lines of up to 16 characters, so nothing is large.
3. Meaning carried by color alone: forecast blocks (yellow / white / teal squares), band day/night blocks.
4. Symbols that do not survive at 3x5: `%` (reads as a Z), the `12` in "MOON 12%".
5. Header titles in the smallest font, dimmer than the body, spending 7 rows to say what the content
   already says ("FORECAST" above MON TUE WED).

**Rule set**

Every rule below is implemented. Rules 1, 2 and 9 are enforced by native tests over every rendered frame (the bold
checker and an edge check); 4 and 5 by the screens' build functions and their tests; 10 in the severe and space screens.

| # | Rule | Test |
|---|---|---|
| 1 | Two text sizes only: **B8** (5x8) for all words, **B12** (7x12) for the one main number. **B16** (10x16) for a single giant value | font used per element |
| 2 | Every lit stroke is at least 2 px wide. 1-px dark gaps inside glyphs are fine | `check_bold.py` passes |
| 3 | 1-px strokes (S5) only on a screen Bob has switched to "compact" himself; never by default | setting, default off |
| 4 | At most 3 text rows, about 10 characters a row, at most 6 items a page | count |
| 5 | More than that: page it (at most 2 pages, 3 s or more each) or drop it. Never shrink it | count |
| 6 | Color never carries meaning alone: add a word (GOOD / FAIR / POOR), a shape or a position | read it in grey |
| 7 | Text is full brightness on black, or white on a bar at 35 % or less. No dark text on a lit bar | palette |
| 8 | Icons are pictures of the thing, 14x10 or larger, 2-px strokes, recognisable in one color | icon sheet |
| 9 | No `&` (write AND). `%` and degree only in B8 / B12, where they have real shapes | glyph list |
| 10 | Alerts pulse between full and 35 %, about 1 Hz, never to black, and settle after 10 s | timing |

**Trade-offs for Rob to decide** (details in section 8)

- **D1. Paging.** Eight screens now show two pages (weather, sun and moon, night sky, severe, bands,
  space, POTA, logbook). The alternative is to drop the second page's content. OK to page?
- **D2. Decodes.** v2 shows three stations (callsign + signal report), CQs / watch list / calls to him
  only. Lost: full message text, grids, other people's QSOs, the fourth line, the band header. Keep the
  v1 four-line view as an opt-in "compact" mode?
- **D3. Clock.** `clock` keeps the callsign bar with a 12-px time; `clock_big` has a 16-px time and no
  callsign. Which is the default?
- **D4. Bands.** v2 shows the rating for now (day or night, the board knows which) as a word. Lost:
  seeing day and night side by side.
- **D5. Dropped items.** Screen titles (FORECAST, NIGHT SKY, WX NOW, LOGBOOK), the weather observation
  time, the grayline end time, "20M TX" on ON AIR, the moon picture on Night sky. Any of these wanted back?
- **D6. Zero.** A slashed zero does not fit B8 (it reads as an 8), so 0 is square and O is round. Accept?

**Look at first:** `assets/mockups/v2/compare/overall.png`, then `forecast.png`, `sun_moon.png` and
`decodes.png` in the same folder, and `assets/mockups/led/font_sheet.png`.

---

## 1. Why: the reasoning

- **Size is not the problem, structure is.** At 80 cm one LED is 3 mm, about 13 arcminutes (17 at 60 cm,
  10 at 100 cm). A 5-px letter is 15 mm tall, far above the acuity limit. It still reads badly because
  each LED is a small bright point with dark space around it, so a 1-px stroke is a dotted line and the
  eye has to join the dots.
- **Too few pixels to tell glyphs apart.** In 3x5, R and K differ by one dot, as do 2 and Z. One dot
  lost to glare or blur changes the letter. That is the "R is hard to read" complaint.
- **Bloom and glare.** Bright LEDs on black spread into a halo, and scatter inside the eye increases
  with age. Halos from single dots overlap into a blur of the same weight as the letter. Thick strokes
  give a solid shape that the halo surrounds instead of replaces.
- **Focus at arm's length.** 60 to 100 cm is the gap between reading glasses and distance glasses. A
  dioptre of defocus is roughly one LED of blur at this distance. The "squint" row in every comparison
  sheet simulates that; it is a rough stand-in, not a measurement.
- **Color fringing.** Each LED is three emitters side by side, so the red, green and blue of a white
  dot are not in the same place. A 1-px white stroke shows colored edges; a 2-px stroke has a white
  middle. I did not find the Bills P4 photo in either repo, so this is the mechanism, not a reading of
  that photo.
- **Precedent.** The Bills Board went through this on its P4 panel and ended at "nothing single-pixel,
  B8 / B12". This panel has the same grid at a smaller pitch and a closer viewer, so the angular size per
  LED is similar or smaller. The same rule should hold; the test card confirms it.

One caution from the squint sheets: bold glyphs have 1-px counters, and under heavy blur 8, B and 0
close up. B8 is still better than the alternatives at this size, but it is the reason for rule 4 (short
lines, known words) and for the test card.

## 2. Fonts

All in `tools/mockups/fonts.py`; sheet at `assets/mockups/led/font_sheet.png`.

| Font | Cell | Stroke | Use | Capacity |
|---|---|---|---|---|
| B16 | 10x16 | 3 px | one giant value (big clock, temperature) | 4 digits and a colon |
| B12 | 7x12 | 2 px | the main number on a screen | 7 digits |
| B8 | 5x8 | 2 px | every word, label and secondary number | about 10 characters (64 px) |
| S5 | 3x5 | 1 px | opt-in compact screens only | about 15 characters |
| F3, F5 | | 1 px | v1; the firmware keeps them only for the hardware test card (font comparison) | |

- B8 is the Bills B8 with changes: **R** is 6 wide with a kicked leg (the Bills R is an A with a square
  corner), **1** has no foot so it is not an I, **8** has a waist so it is not a B or a 0, and `. , ' % ?`
  and a degree block (`*` in the tables) are added. B8 at 2x (10x16) is used for ON AIR and the boot call.
- B8 widths vary (I 4, 1 3, R N Q T Y 6, M W % 7). Lay out by pixel width, never by character count.
- Spacing: 1 px between letters, 4 px between words, at least 3 rows between text rows.
- S5 is F3 with R, K, N, O, D at 4 wide, M and W at 5, and a real `%`. It is more distinct than F3 and
  still a single-pixel font.
- Problem pairs to keep apart in any new glyph: R/A/K, 0/O/D/Q, 8/B, 1/I, 2/Z, 5/S, M/N/W.

## 3. Layout

Two grids, so screens line up as the rotation moves:

- **Text grid:** three B8 rows at y = 1, 12, 23. Row 1 may sit on a header bar (y 0 to 9).
- **Value grid:** header bar y 0 to 9, B12 value at y 11 to 22 (a B8 unit beside it, bottom-aligned),
  B8 line at y 24 to 31.

Rules:

- A header bar is used only when the content does not identify itself. It costs a third of the screen.
- The most important item is the largest or the top row. Labels left, values right-aligned.
- Density: at most 3 rows, 6 items (a label and its value count as one), 2 pages. Pages hold 3 s or
  more, and a screen's dwell must cover all its pages (two 4 s pages fit the default 8 s).
- Keep 1 px clear of the left and right edges, except bars and rails.
- If a value does not fit, drop the least important item on that row. Never switch to a smaller font.

## 4. Color and contrast

- Text colors on black, all at full value: white, amber, yellow, green, teal, magenta. Red text only for
  alert words. Grey (140) is the dimmest text allowed and is for secondary items only.
- Dark grey (40) and the 35 % colors are for bars, unlit moon and progress tracks, never text.
- Pure blue is not a text color: it is the dimmest LED and the eye focuses it worst. Teal replaces it.
- Header bars are at 35 % of their color or less (navy is already there) with full white text on top.
- No dark text on a lit bar. Tried for the "calling you" decode row: the 1-px gaps between dark letters
  become 1-px lit lines. Use bright text on a 35 % bar instead.
- Color-only meaning is not allowed (about 1 in 12 men is red-green color-blind, and yellow / amber and
  white / grey are close on LEDs). Pair color with a word, an icon shape, or a fixed position
  (high temperature left, low right).
- Brightness cap and night dimming stay as in CLAUDE.md. At the night level grey text gets very dim:
  check it on the panel at 38/255.

## 5. Symbols and numbers

- `&`: never. Write AND.
- `%`: B8 and B12 have a 7-px-wide percent. Where there is no room, drop it if the label makes it
  obvious ("CLOUD 12"), do not squeeze it.
- Degree: a 2x2 block at cap height, then the unit in B8 grey ("34" then small "F").
- Times: `7:15A`, `4:33P` on tight rows; `4:34 PM` where there is room. No leading zero in 12-hour time.
  UTC is always labelled.
- Frequencies in MHz with three decimals (`14.074`). Mode in B8 beside it.
- Thousands separator in counts (`9,842`). Signed signal reports keep their sign (`-07`, `+03`).
- Zero is square, O is round, D is flat on the left. Not slashed (decision D6).
- NWS event names wrap by pixel width into at most three rows, with a fixed abbreviation table
  (THUNDERSTORM to T-STORM) for words wider than the screen.

## 6. Icons

- An icon is a picture of the thing: sun, cloud, rain streaks, snow dots, lightning bolt, fog bars, moon.
  A colored square is not an icon.
- Minimum 14x10, 2-px strokes, and it must be recognisable with the color removed. Color is a second cue
  (yellow sun, teal rain).
- One set, defined once in `tools/mockups/v2.py` (`ICONS`): clear, partly, cloudy, fog, drizzle, rain,
  snow, thunder, clear_night, partly_night. Weather now draws the same icons at 2x (28x20).
- The moon is a full disc, 14 px or more, with the unlit part in dark grey and a crescent never thinner
  than 2 px.
- Bars and progress tracks are at least 2 px thick (the logbook bar is 4).
- Sheet: `assets/mockups/v2/led/icons.png`.

## 7. Motion and flashing

- Ambient screens do not move. Pages cut, they do not scroll. Scrolling is only for Bob's custom text.
- Alerts pulse between full and 35 % brightness at about 1 Hz (600 / 400 ms). Never flash to black and
  never above 2 Hz.
- Pulse a bar or rails, not the text being read.
- An alert pulses for its first 10 s, then holds steady. ON AIR in particular is steady after the first
  transmit cycle; it would otherwise flash for half of every operating minute.
- No animation on a screen whose job is a number.

## 8. The screens (v1 to v2)

Mockups: `assets/mockups/v2/raw/` (64x32) and `v2/led/` (previews); comparisons in `v2/compare/`.

| Screen | v2 | Lost or changed |
|---|---|---|
| clock | Callsign bar, B12 time with UTC label, local time row; page 2 the date | Nothing |
| clock_big (option) | B16 time, UTC and local time on one row; page 2 the date (as clock) | Callsign |
| boot | Three calls in B8 lighting in turn, then W2MXL at 2x over SINCE 1969 | "LICENSED" becomes "SINCE" |
| weather_now | 28x20 icon, B16 temperature; bottom row pages wind (with gusts) / feels-like or humidity | Title, observation time; "RH" becomes "HUMID" |
| forecast | One row per day: day, icon, high, low; page 2 the chance of precipitation | Title. Columns become rows |
| sun_moon | Page 1 RISE / SET / GRAY; page 2 moon disc, percent, WAXING | Grayline end time |
| night_sky | Verdict bar (IMAGING GO green, NO IMAGING red), clear hours + dark; page 2 moon bar, moonrise / moonset, aurora | Moon picture, title |
| severe | Event in three B8 rows between pulsing rails; page 2 UNTIL / time / day | "WEATHER ALERT" title |
| bands | SFI, sun or moon, K in the bar; two band groups a page with GOOD / FAIR / POOR for now | Day and night side by side |
| space | SPACE WX bar; page 1 Kp, G level, word; page 2 flare, aurora | "STORM", the R level |
| onair | ON AIR at 2x on red, frequency; mode and band page beside it | "TX" |
| decodes | Three rows: callsign + report. Calls to him: pointer and bar | See D2 |
| decode_call (new) | CALLING YOU bar, callsign at 2x | New tier-1 alert from SPEC section 6 |
| pota | POTA bar with state; row 2 pages activator / park; frequency and mode | Nothing (paged) |
| logbook | B12 total with QSOS; row pages "158 TO 10K" / "5,544 CFM"; 4-px bar | Title |

**Decodes, the hard case.** Four lines of 16 characters need a 3-px-wide font; there is no bold font
that narrow. Options considered:

1. **Callsign view (proposed).** One station a row, three rows, newest at the bottom. Shows only what
   Bob might act on: CQs (green), watch-list stations (magenta), stations calling him (yellow, pointer,
   bar, and the separate CALLING YOU alert). WSJT-X on the PC next to it still has the full text.
2. Two rows of full message under a header: no better than WSJT-X and slower to read.
3. Scrolling full messages: FT8 delivers a batch every 15 s; scrolling text is never where you look.
4. Compact mode: the v1 screen in S5. Offered as an opt-in setting, with the warning that it is the
   style Rob found hard to read.

**Screens not drawn yet** follow the same patterns:

- DX spot: as POTA. Bar "DX" with the band; row 2 callsign; row 3 frequency and mode. Entity pages with
  the callsign.
- Net reminder: bar "NET"; row 2 the net's name (10 characters, set on the setup page); row 3 pages
  the countdown ("IN 12 MIN") and the frequency.
- Contest: bar "CONTEST"; row 2 name; row 3 countdown or "LIVE".
- Custom text: B8, one row, scrolling at 20 px/s or slower, or up to three static rows.
- Setup page: tell Bob the limits where he types (10 characters a row for names).

## 9. Review checklist

Run for every new or changed screen:

1. `check_bold.py` passes (no 1-px strokes or lone pixels).
2. Only B8, B12, B16 (S5 only on a compact screen).
3. Three rows or fewer, six items or fewer, two pages or fewer.
4. Every row fits with its longest real value (widest callsign, three-digit temperature, longest NWS
   event). Decide what drops when it does not.
5. Read the frame in greyscale: is anything now ambiguous?
6. Read the squint image in its comparison sheet: can the main item still be read?
7. Icons: named correctly by someone who has not seen the screen.
8. No `&`; `%` and degree only in bold fonts; UTC labelled.
9. Nothing flashes to black, faster than 2 Hz, or for longer than 10 s.
10. On the panel, from the chair, at day and night brightness.

**Hardware test card.** `assets/mockups/v2/raw/testcard_raw.png`, `testcard_p2_raw.png` and
`testcard_p3_raw.png` put the same words in B8, F5, S5 and F3, the color words, and the confusable
glyphs on the panel. They are pages 2 to 4 of the firmware's "test" screen (serial `t` steps through them; see
first-light item 6 in `firmware/README.md`). Read them from 60 and 100 cm; if S5 turns out readable there, compact
mode is a safer offer than it looks.

## 10. Rendering

```
tools/.venv/bin/python tools/mockups/v2.py          # all v2 mockups, sheets, font sheet, bold check
tools/.venv/bin/python tools/mockups/check_bold.py  # the bold check alone
```

`v2.py` rewrites `assets/mockups/v2/` and `assets/mockups/led/font_sheet.png`, and is the design source for the
firmware: `firmware/tools/gen_fonts.py` (B8, B12, B16, S5, plus F3 / F5 for the test card), `gen_icons.py` (ICONS)
and `gen_expected.py` (every golden frame; it asserts the PNGs in `v2/raw` still match) import it. `ham.py`,
`assets/mockups/raw` and `assets/mockups/led` are v1 history. The firmware's native tests port `check_bold.py`
and run it over every page of every screen with several data and settings variants, so a new screen cannot
regress.

## Owner decisions (2026-12-08)
1. Paging: accepted. The eight two-page screens alternate pages within their dwell.
2. FT8 decodes: three-row callsign view is the default; the v1 four-line view stays as an opt-in "compact" setting. "CALLING YOU" alert screen accepted.
3. Clock: callsign bar is the default; giant time (`clock_big`) is a Display setting.
4. Bands: one GOOD / FAIR / POOR word per band, day or night chosen by the sun at the station's location.
5. Dropped items stay dropped, except ON AIR shows the band: "14.074 FT8 20M" (fit it under the rules).
6. Square zero accepted (no slash).
Extra: the ON AIR banner text keeps a 1 px margin from the panel edges.
2026-12-08: ON AIR holds for the whole QSO (Enable TX on and transmitted in the last 35 s); bright while transmitting, 35 % while receiving; LOGGED, CALLING YOU and severe weather still interrupt.

## Implementation notes (2026-12-08)

What the implementation chose where the mockups left a gap, and the few changes to v2.py itself.

- **ON AIR band (decision 5).** "14.074 FT8 20M" is 75 px in B8, wider than the 62 px a row has, and the 2x
  banner leaves room for one B8 row. So the frequency stays put and the word beside it pages: FT8 (green) on
  page 1, 20M (teal) on page 2, 4 s each. The banner text is asserted to keep at least 1 px from every edge
  (x 2 to 62, y 2 to 17 inside a 20-row banner). Implemented in Phase 3 (below).
- **Bands (decision 4).** Day ratings while the sun is above the horizon at the station, night ratings after;
  without a location, 06:00 to 17:59 local is day. The bar shows which with a picture between SFI and K: the sun
  or the moon (dropped if SFI and K leave less than 16 px). `bands_night` is in the mockups.
- **Clock date (2026-12-20).** Both styles have a second page (`v2.py clock_date`): the local date ("MON DEC 7",
  white, B8) on the navy bar where page 1 has the call, the time in B12 with the callsign style's label, and below
  it the UTC date ("DEC 8 UTC", grey) when it is not the local date, else page 1's bottom line. clock_big's B16 page
  has no room for a date row, so its date page is the B12 layout. The widest dates ("WED SEP 30", 55 px) fit. No
  valid time: one page.
- **Clock (decision 3).** `display.clockStyle`: "callsign" (default) or "big". With `station.bigTime` = local,
  the big digits are local time labelled PM / AM (12 h) or the zone (24 h), and the line below is "21:34 UTC"
  ("21:34Z" on clock_big, where "21:34 UTC" does not fit beside the label). The local line falls back
  "4:34 PM EST" to "4:34P EST" to "4:34 PM" to "4:34P" ("12:34 PM EDT" is 63 px). A call too wide for the bar
  loses its /suffix, then whole glyphs.
- **Forecast.** v2 drew the day at x 0 and the low ending at x 63; both moved 1 px in to keep the edge rule. A high
  wider than 12 px ("104", "-12") would touch the icon, so that row drops its icon. Page 2 (2026-12-20, only when
  the relay sends a chance of precipitation): the day, the rain icon (snow on a snow day) at x 22 and the chance
  right-aligned at x 62 ("100%" leaves a 1-px gap to the icon); a day without one shows "--".
- **Weather now.** Three-digit and negative temperatures use B12 (as designed); when even that is too wide with
  the unit ("-128"), the degree and unit drop. Wind "WNW 12 MPH" (KPH in Celsius mode) drops the unit when it does
  not fit; no wind data is "WIND --", no humidity "HUMID --". The temperature unit and humidity "100%" fit.
  Gusts at least 5 above the wind show as "WNW 12 G24" (the unit drops; a 3-digit pair such as "WNW 112 G124",
  64 px, falls back to the plain wind). Page 2 shows "FEELS 27" instead of the humidity when the feels-like
  temperature is 3 or more from the temperature (2026-12-20).
- **Sun and moon.** GRAY shows the start of the next grayline window, or NOW while one is in progress. The moon
  word is WAXING / WANING, NEW at 0 % and FULL at 100 %.
- **Night sky.** No cloud data shows a dark grey bar with "IMAGING ?" (never GO). Long lines use fixed short
  forms: "DARK TIL 5:41A" (73 px) becomes "UNTIL 5:41A", "NO FULL DARK" becomes "NO DARK", "DARK ALL NIGHT"
  becomes "ALL NIGHT". Aurora: "AURORA HIGH" is 63 px, so "AURORA HI"; "AURORA MED"; "NO AURORA" for unlikely.
  2026-12-20: row 2 of page 1 is the longest run of clear hours in the dark hours still to come, in 24 h hours of
  the forecast grid ("CLEAR 23-03", 62 px at most), from the relay's hourly cloud (night.cloud from an older relay);
  "NO CLEAR HRS" is 68 px, so "TOO CLOUDY". GO = at least one clear hour. Without hourly values in the dark it
  falls back to the night's average ("CLOUD 13%"). Page 2 has a navy bar "MOON 27%" (moon color), then the first
  moonrise or moonset in the dark hours ("SETS 9:14P", "RISES 1:05A", "RISE 10:28P" when "RISES 10:28P" is 63 px;
  "STAYS UP" / "STAYS DOWN" when there is none), then aurora.
- **My station today (`today`, 2026-12-20; v2.py `today`).** The value grid of the clock date page: navy bar with
  TODAY / LAST 15 MIN in white, the number in B12 white with QSOS / HEARD in teal (9,999 QSOS and 256 HEARD fit), a
  grey B8 line: "LAST K9ABC" ("LAST VE3ABC" is 63 px, so a 6-character call stands alone, then its home call), and
  the farthest station: "FAR 640 MI", "FAR 6,759MI", "FAR 12430MI", or the number and unit alone ("10877KM": "FAR
  10877KM" is 63 px); "ON 20M" when no grid gave a distance.
- **Severe.** Page 2 is UNTIL / FROM, the time ("6:00 PM") and TODAY or the weekday; an alert without an end
  time reads UNTIL / FURTHER / NOTICE. Up to three alerts take turns, two pages each, so the screen can stay longer
  than its dwell (pages never go under 4 s). The NWS abbreviation table now covers every word in the NWS event
  list wider than 58 px (ADMINISTRATIVE, ENFORCEMENT, RADIOLOGICAL, STAGNATION, EARTHQUAKE, EVACUATION, HYDROLOGIC,
  DEPRESSION, STATEMENT besides THUNDERSTORM); anything else too wide is cut at a glyph. More than three rows keep
  the first two and the row with the event type (WARNING, WATCH, ADVISORY, ...), so the alert color still marks
  it. The rails pulse for the first 10 s each time the screen comes up, then hold.
- **Space.** The word under Kp follows the G level (MINOR to EXTREME; ACTIVE or QUIET at G0); red bar and text from
  G3. Only page 1's bar pulses. "FLARE X10.5" fits; a wider class drops its decimals.
- **Paging.** Pages split a screen's dwell evenly, at least 4 s each; a one-page screen keeps its dwell exactly.
  "Show now" and every new turn start at page 1.
- **Test card.** The "test" screen is now the hardware test card: page 1 the first-light pattern, pages 2 to 4
  `testcard*` from v2.py. Serial `t` steps through the pages, then turns it off.
- **System screens (Phase 3, v2.py).** WiFi setup pages every 4 s: "ON A PHONE" / "JOIN WIFI", then the AP name
  W2MXL-BOARD (69 px in B8) split after its dash over two yellow rows, under a "JOIN WIFI" bar. No WiFi: an amber
  "NO WIFI" bar, RETRYING, and DOWN 5 MIN (or N HR); shown 4 s each minute once WiFi has been down 60 s, so the
  rotation (with its last good data and ages) keeps running in between. Safe mode: the call in the bar, SAFE MODE
  in yellow, RECOVERING. Updating: UPDATING, LEAVE IT ON, a 4-row progress bar (at least 2 px of fill) and the
  percent. The old S5 versions are in the compare sheets.

### Phase 3 (WSJT-X, 2026-12-08)

- **ON AIR** keeps the frequency and pages the word beside it (decision 5). A mode wider than the room left
  (MSK144) drops its trailing digits (MSK), else is cut at a glyph; outside the band table there is one page. The
  banner pulses for the first 10 s of a transmit session only (rule 10), measured from the first Status with
  transmitting = true after 60 s of RX, so each 15 s FT8 over does not flash anew.
- **Decodes (callsign view).** Up to three stations, one row each, heard in the last 90 s on the current band.
  Who gets a row: calling him first, then watched, then CQs (other QSOs are left out: they are not workable);
  rows are shown in the order heard. The calling-him row has the YEL35 bar and the yellow pointer at x 0 (part of
  the row bar, like a rail; the edge check allows it). A call too wide beside its report drops its prefix or suffix (PJ4/K1ABC -> K1ABC); the report drops
  before the call is cut.
- **Compact decodes** (opt-in, decision 2): v1's four lines in S5 at x 0, full 64 px, newest at the bottom, RX /
  TX in the bar. A message too long drops whole words from the end; `<...>` around hashed calls is removed. It is
  the one screen exempt from the bold and edge rules (rule 3, opt-in).
- **CALLING YOU** is 63 px in B8 with a normal space, so the word gap is 3 px (62 px, x 1 to 62). A call too wide
  at 2x is B8; too wide for B8 it shows the home call (VE3/K9ABC fits B8; KH6/W9XYZ/P shows W9XYZ at 2x).
- **LOGGED** (new): the CALLING YOU layout in green (GRN35 bar, "LOGGED", the call at 2x). Steady, 6 s: a
  confirmation, not an alarm.

## Phase 4 screens (designed 2026-12-13)

Designed in `tools/mockups/v2.py` (functions of the same names), checked by `phase4_fit_tests()` (runs first in
`v2.py`, before any mockup is rewritten) and the bold check. Sheet: `assets/mockups/v2/compare/phase4.png`; one
comparison sheet per screen in the same folder. No rule exceptions. The firmware ports the layouts and the helper
functions named below (they are small and pure); "pages" split the screen's dwell, at least 4 s each, as everywhere.
Alerts pulse their bar (or the stars) 600 / 400 ms for the first 10 s, then hold; the pulse never touches the text.

**Watch treatment (shared).** A watched DX call / DXCC or POTA call / park is the tier-1 version of its screen: same
layout, the bar is magenta at 35 % (`MAG35`, the watch-list color of the decodes) and pulses on both pages, a white
14x10 star (`STAR`) sits centred between the bar's left word and right word, and the watched item is magenta. The
star is the shape cue (rule 6); when the gap is under 16 px the right word drops, never the star (`watch_bar`).

**Frequency + mode row** (`freq_mode`, POTA and DX): spread over x 4..59 as in the approved POTA screen; when that is
too narrow ("28.074 RTTY" is 63 px with a word space) x 1..62 with a 3 px gap (the CALLING YOU precedent); then the
mode drops trailing digits (MSK144 -> MSK); then the mode drops and the frequency centres. Empty mode: frequency
centred. This changes nothing in the approved POTA frames.

### dx_spot (tier 2) and dx_watch (tier 1)

| Field | Source / format | Fallback |
|---|---|---|
| `call` | spot `dxcall` | too wide: drop /P /M /MM /AM /QRP, then cut at a glyph (`fit_call`). The prefix stays: it is the DX |
| `band` | spot `band` ("20M") | empty: the bar shows DX alone |
| `freq` | spot kHz as MHz, 3 decimals ("14.025", "1.830") | |
| `mode` | spot `mode` (CW / SSB / DIGI / FT8 ...) | `freq_mode` chain above |
| `country` | spot `country` (HamQTH or cty.dat spelling) | `country_short`: table `DX_SHORT` (port it), then the rules below. Missing: page 2 row 2 blank |
| `age` | now minus spot `time`, `spot_age()`: JUST NOW, 1..59 MIN AGO, N HR AGO | spots older than `spots.maxSpotAgeMin` leave the rotation |

- Page 1: NAVY bar, DX at x1, band right-aligned to x62; call centred on row 2 (white; magenta when watched); freq +
  mode on row 3. Page 2: the same bar; country centred on row 2 (teal); age centred on row 3 (grey).
- Age is "3 MIN AGO" on page 2, not "3M" in the bar: beside "20M" a bare "3M" reads as a band.
- Country fitting (`country_short`, one 62 px row): normalise (upper case, '.' removed, & -> AND); table; as is if it
  fits; the part before a comma; word abbreviations (ISLANDS/ISLAND -> IS, SAINT -> ST, NORTH/NORTHERN -> N and the
  other compass words, REPUBLIC -> REP, CENTRAL -> C, MOUNT -> MT); drop a leading REPUBLIC
  OF / REP OF / FED REP OF / DEM REP OF / KINGDOM OF / THE; drop "(...)"; keep the part before " AND "; drop
  trailing words from three or more (never ending on OF / DE / DA / THE / AND / ON); "X IS" -> "X"; drop the last inner
  vowel of the longest word until it fits (MONTENEGRO -> MONTENGRO); cut at a glyph (not reached by any name in the
  test list). Examples: Fed. Rep. of Germany -> GERMANY, United States -> USA, Central African Republic -> C AFRICA,
  Trinidad & Tobago -> TRINIDAD, Clipperton Island -> CLIPPERTON, Puerto Rico -> PTO RICO. `DX_TEST_NAMES` holds the
  118 awkward names the test runs; every result is 62 px or less, at least 3 letters, and has no &.
- dx_watch: a spot whose call is in `spots.dxWatch` (or the WSJT-X watch calls) or whose DXCC is a watched one. Pages
  `''`, `_dim`, `_p2`, `_p2dim`. Chime on by default.

### pota_watch (tier 1)

`pota(..., watch='call' | 'park')`: the approved POTA screen under the watch bar ("POTA", star, state). `watch` says
which item matched: 'call' colors the activator magenta (page 1), 'park' the park reference (page 2). Fields as POTA:
`ref`, `call`, `st` (state or location code), `freq`, `mode`. State that leaves under 16 px for the star drops.

### net (tier 3) and net_soon (tier 1)

| Field | Source / format | Fallback |
|---|---|---|
| `name` | setup page, up to 16 characters | one row if it fits, else two rows by words (`name_rows`); a word wider than a row is cut at a glyph |
| day word | from the schedule in the `tz` setting: TODAY, TMRW, else MON..SUN | |
| time | 12 h "8:00 PM" or 24 h "20:00" (the clock setting); in the last 60 min "IN 45 MIN" | |
| `freq` | as entered, MHz ("146.940", "3.920", "1296.000") | |
| `offset` | "-", "+" or "" (simplex, HF) | "" shows the frequency alone |
| `tone` | "PL 100.0", "DCS 023" or "" | "" leaves row 3 empty and the frequency centres (y 17) |

- net: NAVY bar, NET at x1, day word right-aligned. Page 1: name on row 2, time on row 3 (white). Page 2: frequency
  (amber) + offset (white) centred together, tone (grey) on row 3. A lone line on a page centres at y 17.
- Two-row name: page 1 rows 2-3 are the name; page 2 row 2 is the time, row 3 the frequency + offset, and the tone
  drops (it is in the radio's memory channel: the least important item).
- net_soon: fires once, 5 minutes before (`mins` = minutes left, "IN 5 MIN"; 0 or less: "STARTING"). "NET IN 5 MIN"
  is 66 px, so the bar says NET SOON (teal 35 %, pulsing on both pages) and the countdown is the yellow row under the
  name; otherwise the net layout. Two pages of 5 s in the 10 s alert. Chime on by default.

### contest (tier 3, off by default)

| Field | Source / format | Fallback |
|---|---|---|
| `name` | built-in list: use the display names in `CONTEST_NAMES` (each asserted to fit one row); Bob's own up to 16 characters | two rows by words; then the countdown moves to page 2 (centred, y 17) |
| countdown | `contest_when(minutes, live)`: IN 45 MIN / IN 30 HR (under 48 h) / IN 3 DAYS; live: 45 MIN LEFT / 6 HR LEFT / 3 DAYS LEFT | "12 DAYS LEFT" is 65 px: "12D LEFT" |
| `live` | now between start and end | |

- Before: NAVY bar CONTEST; name (yellow) row 2; countdown (white) row 3. One page (two only for a two-row name).
- Live: green 35 % bar CONTEST ON (CONTEST LIVE is 70 px); countdown in green. The words ON and LEFT carry the state,
  not only the color. Words, not "3D 4H": 3D reads as three-D.

### milestone (tier 1)

`n` = the milestone just crossed, with thousands separators ("10,000"; "1,000,000" is 61 px in B12). Shown once per
milestone when the logbook total reaches it (WSJT-X QSO Logged or a manual edit; not again after a reboot: persist the
last milestone shown). B12 number (yellow) at y 3, "QSOS!" (white) at y 20 between two yellow stars that pulse to
35 % for the 10 s. Pages `''`, `_dim`. Chime on by default.

### logbook without a confirmed count, and big totals

- `logbook(total, togo, cfm=None, frac)`: with the count source "manual + WSJT-X" (or QRZ / LoTW not giving a
  confirmed count) there is one page: total, the "N TO 10K" row and the bar; the dwell is not split.
- `togo` = `logbook_togo(n, target)`: "158 TO 10K"; too wide "7,655 TO GO"; then "NEXT 100K" (the bar shows how far).
  `cfm` = `logbook_cfm(n)`: "5,544 CFM"; a million or more "1.2M CFM". `frac` = total / next milestone.
- The total with QSOS beside it fits only up to 4 digits (10,000 is 42 px in B12, 69 px with the label). From 10,000
  the QSOS label drops and the total centres alone (drop the least important item on the row; the screen and the
  TO row say what it counts). 7 digits ("1,234,567") is 61 px. The approved 9,842 frames are unchanged.
- The bar fill is at least 2 px whenever frac > 0 (rule 2; it could be 1 px for a total under 2 % of the target).

### Chimes and tiers (for the rotation wiring)

Tier 1, with chime by default: dx_watch, pota_watch, net_soon, milestone (and the existing CALLING YOU, severe).
Tier 2 while fresh spots exist: dx_spot, pota. Tier 3 ambient: net (the next scheduled net), contest (off by
default), logbook.

## Phase 5 (2026-12-14)

- **Theme (`display.theme`, owner decision 2026-12-14).** The text that is amber by default takes the theme color
  (amber, green or white): the call sign (clock, boot, safe mode), the frequency (ON AIR, POTA, DX, net and their alert
  versions), SET on sun and moon, QSOS on the logbook, the compact decodes header. Amber that marks an alert level
  (NWS advisories and watches, space weather G1-G2, the NO WIFI and BOOT-hold bars) and every other color stay. All
  three are full-value text colors from section 4, so the rules hold at the night level too; `v2.py themes()` writes
  `compare/themes.png` (each themed screen in the three colors, at day and at level 38) and the green and white goldens.
- **Custom text (`custom_text`, ambient; v2.py `custom_text`, `custom_scroll`).** One B8 row at y 12 in the theme
  color, one line at a time. A line that fits 62 px is centred and still for 4 s. A wider one starts at x 1, holds
  1.5 s, moves left at `display.scrollSpeed` x 4 px/s (1-5, so 20 px/s at most, section 7) until its end is at x 62, and
  holds 1.5 s (at least 4 s a line). Glyphs are drawn whole or not at all inside x 1..62, so a moving line never shows a
  cut glyph and the edge columns stay dark: every scroll offset passes the bold and edge checks. Upper case; & becomes
  AND; characters B8 lacks (and `*`, the degree block) are left out. The screen stays for one pass of every line, even
  past its dwell (`ScreenDef::minMs`).
- **License anniversary (`anniversary`; v2.py `anniversary`).** The value grid: a yellow 35 % bar with SINCE <year> in
  white (as the boot screen), the years in B12 yellow (the milestone's celebration color) with YEARS in white beside
  them, LICENSED in the theme color. 110 YEARS is the widest case and fits. Shown on the anniversary of
  `station.licensedDate` (local date in `station.tz`; 29 February -> 28 February in other years) when the years are a
  multiple of 5 and at least 50. Ambient tier with `ScreenDef::alertNow`: once that day it interrupts like a tier-1
  alert for its dwell (bar pulsing, milestone chime), the year kept in `/logbook.json` so a restart does not repeat it;
  then it is an ordinary ambient screen until midnight (steady bar). Quiet hours hold it until they end.
