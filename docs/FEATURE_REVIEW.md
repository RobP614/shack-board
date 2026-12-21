# W2MXL Shack Board: feature and UX review

Independent read-only review, 2026-12-20. Sources: `docs/SPEC.md`, the phase plans, `docs/LEGIBILITY.md`,
`docs/DATA_SOURCES.md`, the manual (`docs/manual/manual.html`), the v2 mockups (`assets/mockups/v2/led/`),
`firmware/webdev/schema.json`, `firmware/data/app.js`, the screen code in `firmware/src/core/screens/`,
`rotation.cpp`, `events.cpp`, `wsjtx.cpp`, the relay feeds, and read-only GETs of the bench board
(`/api/status`, `/api/settings`, `/api/screens`; firmware 0.2.3-beta.1). Where the spec and the code differ, the
code is what is described. Nothing was changed on the board or in the repo other than this file.

Two limits on the evidence. WSJT-X was not running during the review (`wsjtx.active: false`), so everything about
ON AIR, decodes and CALLING YOU is from the code and mockups, not from watching live traffic. And nobody outside
the project has seen the panel at Bob's desk distance; legibility comments are from the LED previews.

---

## 1. Summary verdict

The board is well built and more coherent than most projects of this kind. The panel has one visual grammar
(a 35 % bar on top, two rows below, two sizes of bold type, a colour that always comes with a word), the setup
page is written in plain language with the help next to each control, and almost everything can be switched off.
The household side (clock, weather, sun and moon, night sky) is useful to anyone and needs no ham knowledge. The
WSJT-X side is the part that is specific to Bob and it is the right thing to have built: he is an FT8 operator,
and this is the only data the board gets that no website shows him.

The weaknesses are of three kinds. First, **defaults that assume interests nobody has confirmed**: POTA and
DX-cluster spots are on and take a place in every pass of the rotation showing call signs of strangers, and five
chimes are on. Second, **quiet hours work against both of Bob's hobbies**: from 22:00 the board shows only the
clock, which hides Night sky from an astrophotographer and the decodes from someone who works 80 m (a night band).
Third, **alerts that repeat for as long as their cause lasts** (weather advisories, geomagnetic storms) will read as
nagging on a long winter advisory or a two-day storm. A few cheap additions (the date, moon rise and set, "feels
like" and rain chance that the relay already fetches, QSOs today) would add more daily value than any new feed.

### Top 10 recommendations (value to Bob against effort)

| # | Tag | Recommendation | Value | Effort |
|---|---|---|---|---|
| 1 | **Change** | Quiet hours: add a "dim only, keep the rotation" choice, and suspend clock-only mode while WSJT-X is active. Today 22:00–07:00 hides Night sky and FT8 decodes exactly when he would use them. | High | Low |
| 2 | **Change** | Ship POTA spots and DX cluster spots **off** (or watched-only) until Bob says he wants them. With no watch list they are a stream of unknown call signs in every rotation pass. | High | Trivial |
| 3 | **Change** | Severe weather: add a level filter (warnings / warnings and watches / everything) and show advisories and statements once, not "10 s, each cycle". Same for the space weather alert: once, then leave it to the Band conditions screen. | High | Low |
| 4 | **Add** | The date. No screen shows it. Alternate the clock's bottom line between local time and "SAT DEC 19", and show the UTC date when it differs from the local one (it matters for logging after 7 PM Eastern). | High | Low |
| 5 | **Change** | CALLING YOU chime: verify on the bench whether it fires for every reply to his own CQ (the code suggests it does). If so, default the chime off or limit it to when Enable Tx is off. Ship with only the severe-weather and net chimes on. | High | Low |
| 6 | **Add** | Night sky: moon rise/set and "moon up during darkness", and a clear-hours window instead of one average. An average of 30 % can be four clear hours then overcast. All from data already on the board. | High for Bob | Medium |
| 7 | **Add** | Use what the relay already sends and the panel ignores: feels-like temperature, gusts, and daily rain probability (`relay/src/feeds/wx.ts` fetches all three). | Medium | Low |
| 8 | **Add** | A "My station today" screen from WSJT-X data that never leaves the house: QSOs logged today, last call worked, stations heard in the last 15 minutes and the farthest grid heard. This is the local equivalent of "is the band open for me". | High if he operates daily | Medium |
| 9 | **Change** | Merge the two sets of watch lists (WSJT-X tab and Spots tab) into one, and split the Screens tab into Regular / Live / Alerts groups with the two service screens (Power-on greeting, Test card) moved to System. | Medium | Medium |
| 10 | **Ask Bob** | Four questions before the gift is frozen: POTA? DX chasing or awards? Nets? Which logbook? (Section 8.) The answers decide four screens, three alerts and the logbook source. | High | None |

Also worth a line each: **Keep** ON AIR, QSO logged, Band conditions, Sun and moon, the anniversary screen and the
milestone exactly as they are. **Cut** nothing outright; the compact decodes view and the Test card in the playlist are
the only candidates and both are already off by default.

---

## 2. Per-screen review

Defaults quoted are from `registry.cpp`, `schema.json` and the manual's "screens as supplied" table. "Dwell" is the
`Seconds on screen` value. All two-view screens split their dwell, minimum 4 s a view (`PAGE_MIN_MS`).

### Regular screens

**Clock** (on, 20 s). Call sign in a navy bar, UTC in large digits, local time and zone below; or "Giant time, no
call sign". Hams log every contact in UTC, so a UTC clock is the one item every shack display has.
- Useful to Bob: yes, always. Layout is clear; the call-sign bar is what makes it his.
- Gap: **no date anywhere on the board**. UTC rolls to the next day at 7 PM Eastern (8 PM in summer), which is when the
  UTC date gets written wrong in logs. Add the date as an alternating bottom line.
- Gap: with everything on, the clock is up for 20 s of a roughly 76 s pass (20 + 7 × 8), about a quarter of the
  time. A shack clock that is absent three quarters of the time is a weak clock. Options: a "return to the clock
  after every N screens" setting, or simply a longer default dwell (30 s) with fewer screens on (section 8).
- "Big clock shows" is on the Station tab and "Clock style" is on the Display tab. They belong together.

**Weather now** (on, 8 s, 2 views). Icon, temperature, then wind (view 1) or humidity (view 2). Clear and the
strongest of the household screens. The relay already delivers `feels` and `gust` and the panel does not use
them; in a cold climate "FEELS 21" is worth more than humidity. Make the second view feels-like when it differs
from the temperature by 3° or more, otherwise humidity.

**Forecast** (on, 8 s). Three rows: day, icon, high (white), low (blue-green). Legible. The relay fetches
`precipitation_probability_max` and it is not shown. A second view with "MON 80%" style rain chances would answer
the question people actually ask a forecast. Three days is enough for this panel.

**Sun and moon** (on, 8 s, 2 views). View 1: RISE, SET, GRAY. View 2: moon disc, percent lit, WAXING/WANING.
"GRAY" is the grayline: the band of twilight around sunrise and sunset when low-band signals (80 m and 40 m)
travel unusually far along the day/night boundary. Bob works 80 m, so this is relevant to him, though an operator
with 55 years of experience knows roughly when his sunrise is. The screen is fine. "GRAY 3:50P" is cryptic to a
non-ham reader; the manual explains it. The moon view duplicates "MOON 27%" on Night sky; see below for what to
put there instead.

**Night sky** (on, 8 s, 2 views). Bar: IMAGING GO (green) / NO IMAGING (red) / IMAGING ? (grey). View 1: mean cloud
cover across astronomical darkness, and when darkness starts or ends. View 2: moon percent and aurora chance.
- Verdict logic (`sky.cpp`): GO when the average hourly cloud cover between astronomical dusk and dawn is at or
  below "Clear enough for astrophotography" (default 30 %). Unknown is never GO. That is a sound, honest rule.
- It is the right first-order information for an imager: cloud and darkness decide whether to set up at all. What
  it does not have, in order of how much an imager would miss it:
  1. **Moon up or down during darkness.** 27 % lit means little if the moon sets at 9 PM, and a lot if it is up all
     night. Moon rise/set can be computed on the board (`astro.cpp` already has the moon's position for phase).
     Show "MOON SETS 9:14P" or "MOON UP ALL NT" in place of the bare percent.
  2. **A clear window instead of an average.** "CLEAR 9P-1A" is what he plans around. The 13 hourly values are
     already on the board.
  3. **Wind and dew.** Gusts shake a telescope and a small dew-point spread fogs optics. Open-Meteo has both at no
     extra request. One row: "GUST 22" in red above a limit.
  4. **Seeing and transparency.** Not in Open-Meteo. 7Timer's ASTRO product has them and is free, but it publishes
     no clear terms and is often slow; treat as optional and only after asking Bob whether he uses a forecast like
     Astrospheric or Clear Outside already. If he does, the board cannot beat it and should not try.
  5. **Tomorrow night.** Imagers plan a day ahead. A third state on the bar ("TMRW GO") is possible from the same feed.
- The verdict ignores the moon. Do not fold it into GO/NO-GO (narrowband imagers work under a full moon); show it.
- Quiet hours hide this screen at night (recommendation 1).
- Aurora on this screen is reasonable for a northern location and costs nothing. Keep.

**Band conditions** (on, 8 s, 2 views). Bar: SFI (solar flux index, the sun's radio output; higher is better for
the high bands) and K (how disturbed the earth's magnetic field is, 0–9; lower is better), with a sun or moon to
say whether the ratings are the day or night set. Below: GOOD / FAIR / POOR for 80–40 and 30–20 (view 1), 17–15 and
12–10 (view 2).
- This is the N0NBH "HF conditions" banner that most ham websites carry. Hams recognise it instantly. It is a
  world-wide generic estimate from solar numbers, not a prediction for his path or his antenna, and experienced
  operators treat it as a mood indicator. As ambient information it is right for this panel. Keep, default on.
- The split puts his three main bands (80, 30, 20) in view 1. Good.
- "K2" here is HamQSL's K; the alert screen says "KP 6.3"; the setting says "Kp". Use one term (section 5).

**Next net** (on, shows only when a net is entered; 2 views). A net is a scheduled on-air meeting on a fixed
frequency (club, emergency service, traffic handling). View 1: name and time or countdown. View 2: frequency,
repeater offset and tone. Useful only if Bob checks into nets; his profile (FT8 on HF) does not suggest it, but
many long-licensed hams have a weekly club net. It costs nothing while the list is empty. The offset/tone fields
are for VHF repeaters; fine. Keep.

**Next contest** (off by default; `screenEnabledByDefault`). Next contest name and countdown, then "CONTEST ON" with
time left. For a non-contester the value of a contest calendar is knowing why the bands are full this weekend.
The built-in list is the big CW/SSB/RTTY events. An FT8 operator is more likely to notice or enter the digital
ones, which are missing: ARRL Digital Contest (June), World Wide Digi DX (late August), FT Roundup (December), and
the FT4/FT8 activity in ARRL Field Day is already there. Add those three by rule. Default off is right. Note the
spec and plan say "CONTEST LIVE"; the panel says "CONTEST ON". The 30-day lead is long: a screen that says "CQ WW CW
IN 26 DAYS" every pass is noise. Seven days is enough.

**Logbook total** (on, shows only when the total is above zero; 2 views). Total QSOs, "158 TO 10K", progress bar;
view 2 the confirmed count ("CFM"). The count is typed in once and the board adds one per WSJT-X "QSO Logged".
- This is a sentimental screen more than a useful one, and that is fine for a gift. Bob is about 160 contacts from
  10,000, so the milestone will happen within weeks of use. That is a good moment to have built.
- Risks: the manual count drifts from his real log (contacts made outside WSJT-X, on the other radio, or deleted
  duplicates), and the confirmed count never changes because nothing updates it. After the 10K moment a static
  "5,544 CFM" is stale data with no age stamp. Suggest hiding the confirmed view unless a real source is linked, or
  labelling it with the date it was entered.
- Add "TODAY 12" (QSOs logged today, local) as the second view. It changes daily, which a total near 10,000 does not.

**My own messages** (on, shows only when a message exists). Up to 5 lines, scrolled if long. Harmless, and the kind
of thing a technical writer may enjoy. The rule that the screen stays until all five have been shown means five
long lines can hold the panel for over a minute; show one line per turn instead, the way spots do.

**License anniversary** (on; only on the day, in years 50, 55, 60...). "SINCE 1969 / 60 YEARS / LICENSED". Interrupts
once with the fanfare, then stays in the rotation until midnight. Well judged. The setting default is
`1969-01-01`; Rob must enter the real date or the 60th will fire on New Year's Day 2029. Put that on the gift
checklist.

### Live screens

**FT8 decodes (WSJT-X)** (on, 8 s; only while WSJT-X is active and has something to list). FT8 is a digital mode
where the computer decodes short fixed messages every 15 seconds. The screen lists up to three stations heard in
the last 90 s with their signal reports: yellow = calling him, purple = on a watch list, green = calling CQ (an
open invitation to anyone).
- Honest assessment: WSJT-X shows all of this, better, on a monitor 50 cm away. Its value is as a glance when he
  is not looking at the PC (reading, at the bench) and wants to know whether the band is alive. For that purpose
  a count would serve better than three call signs: "20M 14 HEARD", "FARTHEST VK", then any watched or calling
  station. Three green CQ calls picked from thirty are close to arbitrary.
- The large-letter default is right. The "Small-print decodes" option breaks the project's own legibility rule
  and duplicates the WSJT-X window; keep it as the opt-in it is, or drop it.
- While he transmits with Enable Tx on, ON AIR holds the panel, so this screen is seen only while he monitors.

**Parks on the Air spots** (on, 8 s, 2 views). POTA is an award programme: "activators" operate portable from
parks, "hunters" at home try to contact them. A spot is a notice that an activator is on a given frequency now.
- Useful only if Bob hunts parks. If he does, a rotating single spot is still a slow way to hunt; hunters keep the
  POTA web page open and sort by band. The valuable part is the **watch alert** (a friend's call or a wanted park).
- If he does not hunt, this is an unknown call sign and a park number every pass. The bench board had 6 fresh
  POTA and 8 fresh DX spots at the time of the review, so both screens are in every pass, all day.
- Spots are not filtered by whether he could hear them. A CW spot on 40 m from the far side of the continent at
  noon is not workable. Recommendation: default off; when on, offer "watched only".
- Default bands omit 80 m, one of his three main bands. Add it.

**DX cluster spots** (on, 8 s, 2 views). The DX cluster is a world-wide network where operators post "I am hearing
station X on frequency Y". "DX" means a distant, usually foreign, station. View 1: call, frequency, mode. View 2:
country and age.
- The help text says "rare and distant stations". The code does not do that. `relay/src/feeds/dx.ts` serves the
  newest 20 HF spots from anywhere, posted by anyone: a German station spotted by an Italian, or a US station
  spotted by another US station, appears the same as a rare one. Nothing checks that the station is DX from his
  location or that the spotter is on his continent.
- Two fixes make this screen mean something: (a) request spots from North American spotters only (HamQTH v2 has a
  `fromCont` parameter per `docs/DATA_SOURCES.md`), and (b) drop spots whose country is his own. Then "JAPAN, 20M,
  3 MIN AGO" means "someone near you is hearing Japan now", which is a real band-opening hint.
- As with POTA, the watch alert (a DXpedition call, a wanted country) is the part with lasting value. Default
  off or watched-only until he says he chases DX. His QRZ numbers (thousands of confirmed FT8 contacts) suggest
  he may well chase DXCC or grids; ask.

### Alert screens

**ON AIR** (on; holds for the whole QSO; no chime). Red banner, frequency, mode and band alternating. Full red
while transmitting, dim red between his transmissions while Enable Tx is on.
- This is the showpiece and it reads across a room. Its practical use is telling the household he is
  transmitting. For FT8 there is no speaking, so it matters less than it would for voice, but as a desk object it
  is the screen people will remember. Keep, on.
- Consequence to be aware of: an operator calling CQ with Enable Tx on for an hour gets a static sign for an hour
  and none of the other screens. The frequency on it is already on the radio in front of him. A per-screen choice
  would help: "Hold for the whole QSO" (now) / "Show for a few seconds, then return to the rotation" / off.
- "Seconds on screen" on this card only changes how fast the two views alternate. The manual says so; the card
  itself does not.

**Calling you (WSJT-X)** (on, 10 s, chime on). Caller's call sign large under a pulsing "CALLING YOU" bar when a
decoded message is addressed to his call. Suppressed for the station in WSJT-X's DX Call box and for the same
caller within 2 minutes.
- Useful when he is monitoring and someone calls him unprompted, or tail-ends after a QSO.
- Concern (from `wsjtx.cpp` `onDecode`, not observed live): when he calls CQ, every station that answers is by
  definition not yet in the DX Call box when its decode arrives, so each answer raises the alert and the
  two-note chime. On a good band that is a chime every minute or so (the chime limiter allows one per kind per
  minute) on top of WSJT-X's own red highlight. Test this with real traffic before the gift. Likely right default:
  screen on, chime off, or chime only when Enable Tx is off.

**QSO logged (WSJT-X)** (on, 6 s, silent). Green "LOGGED K9ABC". A satisfying confirmation at the right moment and
it does not make a sound. Keep.

**Severe weather alert** (on, 10 s, 2 views, each cycle; chime for warnings only). NWS event name between pulsing
rails; red for Severe/Extreme, amber for lesser ones; view 2 the end time.
- Good: red/amber tiers, chime only for a new warning, and the manual's "not a safety device" note.
- Problem: every product is shown, including advisories and statements, and "an alert returns while its cause
  lasts" as the first screen of every pass. A Winter Weather Advisory or a Special Weather Statement can last a
  day or more; that is 10 s out of every 85 s for 24 hours. This is the most likely source of "it keeps
  flashing at me". Add a level filter and show non-warnings once, then a few times an hour.
- The switch is "Severe weather alerts" on the Location tab, the screen is "Severe weather alert" on the Screens
  tab and the chime is on the Alerts tab. Three places for one feature.

**Space weather alert** (on, 10 s, 2 views, each cycle, silent). Kp, G-level and a word; flare class and aurora.
Appears at Kp ≥ 5 or X-ray flux ≥ M class (both adjustable).
- What it tells an operator: a geomagnetic storm (high Kp) makes HF noisy and weak, especially on northern
  paths, for hours to days; a strong flare blacks out HF on the sunlit side for minutes to an hour. Knowing
  explains "why is the band dead". Useful to any HF operator, and the aurora line also serves the astrophotographer.
- Same repetition problem: a G1 storm lasts many hours and the alert leads every pass throughout. Show it once
  when the threshold is first crossed and again if the level rises; in between, the K in the Band conditions bar
  carries it. Default thresholds (Kp 5, M) are sensible.

**Watched DX station or country / Watched POTA park or station** (on, 10 s, chime on). Purple bar with a star; once
per spot. These are the best use of the spot feeds and should stay on even if the plain spot screens are off.
Check that the alert still works with `potaEnabled`/`dxEnabled` on but the rotation screens set to Skipped (it
should: the alert is a separate screen), and say so on the Spots tab. "The same station on a different frequency
counts as a new spot": a DXpedition moving every few minutes will chime repeatedly; limit to once per call per
band per 30 minutes.

**Net starting soon** (on, 10 s, chime on). "NET SOON / ARES NET / IN 5 MIN", then frequency. A reminder he asked for
by entering the net. Right default.

**Logbook milestone** (on, 10 s, fanfare). "10,000 QSOS!" with stars. Fires only on a WSJT-X-logged contact. Keep.
If his 10,000th contact is made in quiet hours it is shown dimmed and silent, which is correct.

### System screens

**Power-on greeting** (always at start; "Skipped" in the playlist). WN2MXL → WA2MXL → W2MXL, then "W2MXL SINCE
1969". The most personal thing on the board. Keep. Having it also appear as a card in the Screens tab with a
switch that does not stop it playing at power-on is confusing; see section 5.

**Setup page address** (10 s after first connect; BOOT pressed once). Name, then IP. Exactly what someone needs
three years later when they have forgotten the address. Keep.

**WIFI SETUP / WIFI FAILED / NO WIFI / WIFI RESET / HOLD TO RESET / RESETTING / PINNED / UNPINNED / UPDATING / SAFE
MODE.** All plain words, consistent bars (navy = information, amber = attention, dark red = destructive), and each
says what to do. NO WIFI appears 4 s a minute rather than taking over, which is right. "RECOVERING" in grey on
SAFE MODE is hard to read on the preview; make it white. No changes needed otherwise.

**Test card** (off). Service screen. Belongs on the System tab only.

---

## 3. Ham radio applications coverage

### Covered

| Shack-display use | Where | Comment |
|---|---|---|
| UTC and local time | Clock | No date (add). |
| Band conditions, SFI, K | Band conditions | Generic N0NBH ratings; fine as ambient. |
| Solar flare / geomagnetic storm / aurora | Space weather alert, Night sky | Covered; reduce repetition. |
| Gray line | Sun and moon ("GRAY") | Time of the next window only. Enough. |
| Transmit indicator | ON AIR | The best screen. |
| Who is calling / on the band | Calling you, FT8 decodes | Decodes would be better as a summary. |
| Spots (POTA, DX cluster) with watch lists | 2 live + 2 alert screens | Watch alerts good; plain spots unfiltered. |
| Net reminders | Next net, Net starting soon | User-entered; fine. |
| Contest calendar | Next contest (off) | Built-in rules; add the digital contests. |
| QSO count and milestone | Logbook total, milestone, QSO logged | Manual count; no confirmations feed. |
| License anniversary | Anniversary screen, greeting | Done well. |

### Missing and worth adding

1. **Date / UTC date** (Add; low effort). Covered above.
2. **"My station today" from WSJT-X** (Add; medium effort, no feed, no privacy cost). The board already parses
   every decode and every logged QSO. From those alone: QSOs today, last station worked, unique stations heard in
   the last 15 minutes on the current band, and the farthest one (CQ messages carry a grid square; distance from
   his own grid is a few lines of maths that `astro`/grid code already has the pieces for). This answers "is the
   band open for me, with my antenna, now" better than any generic rating, and nothing leaves the house.
3. **PSK Reporter "where am I heard"** (Ask Bob; medium effort). PSK Reporter collects reception reports from
   thousands of FT8 stations; querying by his call sign gives who heard him, where, and how far. For an FT8
   operator this is the most interesting single number after a session ("HEARD IN 23 COUNTRIES, FARTHEST ZL").
   Feasibility: one relay endpoint, one query per 5 minutes at most (PSK Reporter asks automated clients not to
   poll faster and has been tightening on heavy users; check its current terms before building, and identify the
   client). Cost: his call sign would go to the relay and to PSK Reporter, which changes the privacy table in the
   manual ("the board does not send ... your call sign"). His call and reception reports are already public
   there, but it should be opt-in.
4. **DX spots heard on his continent, excluding his own country** (Change; low effort). Covered above; turns the
   DX screen into a real band-open hint with the existing feed and request rate.
5. **Digital contests in the built-in list** (Add; low effort).
6. **Confirmations from LoTW or QRZ** (Ask Bob). The spec says he uses both LoTW and eQSL, and the logbook
   source is deliberately pluggable. Honest feasibility:
   - QRZ Logbook API needs his XML-level subscription and an API key; the board calls it directly; one STATUS call
     an hour is polite. Clean if he subscribes.
   - LoTW has no key system: the query (`lotwreport.adi`) takes his LoTW user name and password in the request.
     Storing his ARRL password on a hobby device with an unencrypted setup page is a worse trade than the QRZ
     key. A daily pull is polite and enough. Offer only if he wants it and understands that.
   - "NEW CONFIRMATION: JA1XYZ" once a day would be a pleasant screen, but it is the highest-effort item here.
7. **Band activity from the DX feed** (Add; low-medium effort). Count of North American-heard spots per band over
   the last 30 minutes ("15M 9 · 10M 14 · 12M 2"). No new feed. A reasonable alternative to item 2 when WSJT-X is off.

### Evaluated and not recommended (or low priority)

- **Propagation to specific regions / MUF maps.** Real prediction needs VOACAP-style modelling or ionosonde
  data (KC2G publishes MUF data; terms would need checking). The output does not reduce to three rows of ten
  characters in a way that beats items 2, 4 and 7. Skip.
- **Gray-line map.** A 64×32 world map with a terminator is a popular LED-matrix demo and looks good, but it breaks
  the legibility rules (single-pixel coastlines) and tells him less than "GRAY 3:50P". Skip, unless wanted purely
  as decoration.
- **Satellite passes.** Needs orbital elements (CelesTrak allows polite automated fetches, a few a day) and an
  orbit propagator, best run in the relay. A vertical HF antenna and an FT8 habit do not suggest satellite work.
  Ask Bob; otherwise skip. An ISS *visible* pass for the sky-watcher is the same machinery and equally optional.
- **DXpedition notices.** No free feed with published terms; the well-known calendars are web pages whose owners
  do not invite scraping. The watch list already covers the real need: he types the DXpedition's call and gets an
  alert when it is spotted. Mention that use in the help ("Stations to watch for" already says "DXpeditions").
- **WA7BNM contest calendar.** Correctly not fetched (terms forbid automated access). The rules list is the
  right approach.
- **QSO of the day / random past QSO.** Needs the full log on the device. Skip.

### Existing ham features of low value as built

- Plain POTA and DX spot rotation with no filter for relevance (fix or default off).
- Small-print decodes (already opt-in).
- The confirmed count with no source behind it.
- Contest countdown 30 days out.

---

## 4. Non-ham and household applications

**Clock.** Good. Add the date. Consider day-of-week on the same line.

**Weather now / Forecast.** Good and readable. Add feels-like and rain chance (already fetched). Three days is
enough. There is no hourly view and none is needed.

**Severe weather.** Right feature for the household, wrong repetition for advisories (section 2).

**Sun and moon.** Sunrise and sunset are covered. Missing: moon rise and set, and day length is not needed. The
moon view would be the place for "RISES 11:42P".

**Night sky / astrophotography.** Covered above. In short: the screen has the two things that decide a session
(cloud, darkness) and a threshold he sets himself, which is the right design. It lacks whether the moon is up
during darkness, a clear-hours window, wind/dew, and seeing/transparency. The first three are cheap and local or
already-fetched; the last needs another source with unclear terms. Astronomical dusk/dawn is the correct
definition of "dark" for imaging and the high-latitude cases ("NO FULL DARK") are handled.

**Aurora.** A Kp-and-latitude estimate labelled LOW / MED / HI. It is a rough guide and the screen presents it as
one. Adequate. NOAA's Ovation model gives a real probability by location, but the JSON is about 900 KB; the relay
could reduce it to one number. Only worth it if Bob photographs aurora.

**Planets visible, meteor showers, ISS.** A meteor-shower line ("GEMINIDS PEAK TONIGHT") is a static table of a
dozen dates and would suit the Night sky screen at no feed cost. Planet visibility needs ephemeris code for small
benefit. ISS: see section 3. None is necessary.

**Custom messages.** Enough. Family messages via the relay were rightly deferred: remote text appearing on a
parent's desk is the feature most likely to feel intrusive, and it would need abuse controls.

**Indoor temperature.** The controller has an SHTC3 sensor. It sits behind a warm LED panel and would read
several degrees high. Do not add.

**What is enough:** clock, weather now, forecast, sun and moon, night sky. With the date, feels-like, rain chance
and moon rise/set, the household side is complete.

---

## 5. UX unity

### What is consistent

- **Panel grammar.** Bar + two rows; B8 words, one B12/B16 value; white for the reading, grey for secondary; a
  colour never without a word (GOOD/FAIR/POOR). Navy bars are neutral, green bars good news (IMAGING GO, LOGGED,
  CONTEST ON), red is transmit or danger, purple with a star is "on your watch list", amber is caution.
  The table "What the colors mean" in the manual matches the code (`colors.h`, the draw functions).
- **Three kinds of screen** with the same names on the page, in the manual and in the code: Regular, Live, Alert.
- **Setup page voice.** Labels are first person and plain ("My call sign", "Warn me before a net (minutes)",
  "Forget spots after (minutes)"). Help text says where the related setting lives. Save is per tab with a visible
  unsaved marker. The live picture at the top is the best single feature of the page.
- **Secrets and safety.** Password nudge, masked secrets, confirmation on destructive tools.

### Inconsistencies and confusions (specific labels)

1. **Two sets of watch lists.** WSJT-X tab: "Stations to watch for", "Countries to watch for (call prefixes)",
   "Grid squares to watch for". Spots tab: "DX stations to watch for", "DX countries to watch for (call prefixes)",
   "Parks and stations to watch (POTA)". They overlap unevenly (`feeds.cpp` lines 181–182, `spots.cpp` `dxWatched`):
   a call in the WSJT-X list also raises the DX alert, but a prefix in the WSJT-X list does not, and nothing on the
   Spots tab colours a decode. Bob will type JA in one place and wonder why the other screen ignores it. Make one
   "Watch list" (calls, prefixes, grids, parks) that every screen uses.
2. **Yellow means two things.** "Calling you" (the alert tier) and "FAIR" / countdowns. Amber also means two
   things: the user's Text color and "weather advisory / space weather". With Text color set to Amber (the
   default), a frequency and a caution are the same colour. It works because position disambiguates, but it is
   the one soft spot in the colour language. The cheapest fix is to stop calling the theme colour by a caution
   colour's role: leave as is, but do not add more amber meanings.
3. **"Text color" changes less than its name says.** It recolours the call sign, frequencies, "SET", "QSOS",
   "LICENSED" and custom messages. The help needs a 90-word list of exceptions to explain this, which is a sign
   the setting is not doing what a user expects. Either rename it "Accent color" or apply it more widely.
   (`PHASE5_PLAN.md` records the decision as "the main text colour on every screen follows the theme"; the code
   and manual implement the narrower version.)
4. **K, Kp.** Panel: "K2" (Band conditions), "KP 6.3" (Space WX). Setting: "Geomagnetic storm alert at Kp". These
   are different measurements from different sources and can disagree on screen at the same moment. Use the NOAA
   Kp in both places, or label the bar "KP".
5. **Screen names against panel words.** "Net starting soon" / "NET SOON"; "Next contest" / "CONTEST", "CONTEST ON"
   (spec and schema history say "CONTEST LIVE"); "Logbook milestone" (screen) / "Next big goal" (setting) / "Chime
   for a logbook goal" (chime); "Parks on the Air spots" / "POTA"; "DX cluster spots" (screen) / "DX spots" (setting).
   Pick "goal" or "milestone" and use it in all three places.
6. **Features split across tabs.** Severe weather: switch on Location, screen on Screens, chime on Alerts.
   Quiet hours: times on Display, "Alerts during quiet hours" on Display, chime switches on Alerts. Clock: "Big
   clock shows" and "24-hour local time" on Station, "Clock style" on Display. Contests live on the tab titled
   "Nets". "Clear enough for astrophotography" is on Location. The Alerts tab is in practice "Space weather
   thresholds and chimes". Suggested regrouping, still ten tabs: Station · Location · Clock and display · Weather
   and sky · WSJT-X · Logbook · Spots and watch list · Nets and contests · Screens · Alerts and sounds (all alert
   switches, thresholds, chimes, quiet-hours behaviour) · System.
7. **The Screens tab is one flat list of 25 cards** in registry order, mixing regular screens, alerts (whose
   position, the manual admits, "has no effect"), the Power-on greeting (whose switch does not stop it playing at
   start) and the Test card. Reordering means stepping a card past ten alert cards with arrows. Group it:
   "Rotation" (reorderable: regular and live), "Alerts" (switch and seconds only), and move greeting and test card
   to System > Tools.
8. **Two ways to turn a feature off.** "Parks on the Air spots" switch on Spots stops the feed; "Skipped" on the
   Screens card hides the screen but keeps fetching. Same for "Show WSJT-X on the board" against four screen
   cards, and "Severe weather alerts". Defensible, but the cards should say "also controlled by: Spots tab".
9. **Rotation rules.** Understandable as documented: order, dwell, skip when stale, alerts interrupt, ON AIR
   holds. Two things are not as the spec states: live screens do not get "2× frequency" (they sit in the playlist
   at their `order` like any other screen), and that is the better behaviour. The surprising rules are "an alert
   returns each cycle while its cause lasts" and "My own messages stays until every message has been shown".
10. **Stale data.** `CLAUDE.md` asks for "last good data kept with an age stamp". The panel shows no age; screens
    drop out instead (weather after 2 h, bands after 6 h). Dropping out is the better choice on this panel; the
    manual says so plainly. The setup page carries the ages. Fine, but the spec line is not what was built.
11. **Hidden and empty settings.** `station.name` and `logbook.qrzKey` are hidden "for a later update"; the live
    settings also carry empty `events` and `messages` sections and a leftover `alerts.chimeNightMute` key on the
    bench board. Invisible to Bob; tidy before the gift so a backup file reads cleanly.
12. **Pinning** is only on the BOOT button on the back of the controller, with a 0.4 s double-press. For a
    75-year-old reaching behind a panel that is awkward. Add "Keep this screen for an hour" beside "Show on board
    now".

---

## 6. Intrusiveness and privacy

### Sound

- Five chimes are on by default at volume 50: calling, watched spots, net, severe weather, goal. Limits are good
  (one per event, same kind at most once a minute, 10 s between any two, silent in quiet hours, amp off between
  chimes). The volume slider and Test button at the top of every tab are exactly right.
- Still, a gift that makes unexplained noises in the first hour is the classic way to get unplugged. Recommended
  as-shipped: master on, volume about 30, **on:** severe weather warning, net, goal/anniversary; **off:** calling
  you (until verified, section 2) and watched spots (nothing to watch until he fills the list; switch it on in
  the same step as adding a call).
- A warning at 3 AM is shown dimmed with no chime. Correct for a desk display that is "not a safety device".

### Light

- Pulses are 1 Hz between 100 % and 35 %, never to black, and stop after 10 s. That is restrained.
- Brightness capped at 90/255 with 38 at night; the bench board is set to 50 and 15, which suggests the defaults
  are brighter than Rob found comfortable. Ship the values Rob actually settled on. Even "clock only, dimmed" may
  be too much light for a room used for dark adaptation before imaging; a "panel off during quiet hours" choice
  would cost little.
- Repeating alerts (advisories, storms) are the main nag risk. Covered above.

### Data leaving the house

From the manual's Privacy table, confirmed against `feeds.cpp` and the relay:

| Leaves | To | Comment |
|---|---|---|
| Location rounded to about 1 km, units | Relay → Open-Meteo, NWS | Reasonable. |
| Bands, modes, skimmer switch | Relay | Harmless. |
| Watch lists (calls, prefixes, parks) | Relay | Reveals who and what he follows to the relay operator, who is his son. Acceptable; the page says so. A fully local match (the board already re-checks in `dxWatched`) would remove the need, at the cost of the relay's "watched spots are never cut by the cap". |
| Firmware version and channel | Relay; binary from GitHub | Normal. |
| Time requests | NTP pools | Normal. |

Not sent: call sign, QSO counts, anything from WSJT-X, passwords. The microphones and motion sensor on the
controller are not used by the firmware (no capture code in `firmware/src`); the manual's specification table
could say "the board has microphones; the software does not use them", because a technical reader will see them on
the board and wonder.

Other points:
- **Automatic updates.** Nightly, plus an "urgent" path at any time of day, with no off switch (Stable/Beta only).
  For a set-and-forget gift that is the right default, and rollback is proven on the bench. But the board's
  behaviour can change without Bob doing anything. Two courtesies: show "Updated to vX on <date>: <one line>" on
  the setup page, and make sure the urgent path does not restart the board while ON AIR is up (not checked in
  this review).
- **Dependence on Rob's relay.** Every internet screen stops if the Worker or its paid plan lapses. Clock, sun and
  moon, darkness times, WSJT-X screens, nets, contests and the logbook keep working. That is a graceful failure,
  and worth one sentence in the manual's "What the board needs".
- **Setup page without a password** is open to anyone on the home Wi-Fi, with a visible reminder. Appropriate.
- Nothing on the board reports usage back to Rob. Keep it that way; do not add remote status.

---

## 7. Customisation coverage

| Capability | Status |
|---|---|
| Turn each screen and alert on/off | Yes (Screens tab; plus feature switches on WSJT-X, Spots, Location). |
| Reorder | Yes for the rotation, by arrows in a 25-card list (awkward). Alert order is fixed. |
| Dwell per screen | Yes, 3–120 s. |
| Colours | One accent colour (Amber/Green/White). Meaning colours are fixed, which is right. |
| Brightness, night brightness | Yes, capped. |
| Mute sounds | Master switch, volume, five per-kind switches, quiet-hours behaviour. Complete. |
| Thresholds | Imaging cloud limit, Kp, flare class, net warning minutes, spot age, bands, modes. |
| Clock format | UTC/local big, 12/24 h, two styles. |
| Backup/restore | Yes. |

Gaps:
1. Quiet hours cannot be "dim only" or "panel off"; it is clock-only or nothing (set start = end).
2. No severity filter for weather alerts; no "once only" for repeating alerts.
3. No "watched only" mode for POTA/DX.
4. ON AIR cannot be set to brief; it is hold-for-the-QSO or off.
5. No per-view control: a two-view screen always shows both (for example, wind and humidity).
6. No pin or "keep this screen" from the setup page.
7. No way to make the clock recur more often than once a pass.
8. Night sky has one threshold (cloud). A moon limit and a wind limit would let him define his own GO.
9. Updates cannot be deferred or set to manual.
10. Per-screen `options` exist in the schema (`optionsSchema` is "[]" for every screen) but none is used. Items 4,
    5 and 8 are what that mechanism was built for.

---

## 8. Suggested first-run profile

### As shipped

| Screen | Ship | Dwell | Note |
|---|---|---|---|
| Clock | On | 30 s | With the date line. First in the list. |
| Weather now | On | 8 s | |
| Forecast | On | 8 s | |
| Sun and moon | On | 8 s | |
| Night sky | On | 8 s | Cloud limit 30 % until he sets his own. |
| Band conditions | On | 8 s | |
| Logbook total | On | 8 s | Rob enters the starting total at setup with Bob. |
| FT8 decodes | On | 8 s | Appears only while WSJT-X runs. |
| ON AIR, QSO logged | On | — | |
| Calling you | On, **chime off** | 10 s | Until tested against real CQ traffic. |
| Severe weather alert | On, warnings and watches | 10 s | Chime for warnings on. |
| Space weather alert | On, once per event | 10 s | Silent. |
| Logbook milestone, License anniversary | On | 10 s | Fanfare on. Enter the real license date. |
| Next net, Net starting soon | On | — | Invisible until he adds a net. |
| My own messages | On | — | Invisible until he adds one. |
| Parks on the Air spots, DX cluster spots | **Off** | — | Turn on after the questions below. |
| Watched DX / POTA alerts | On, chime off | 10 s | Nothing fires until a watch list exists. |
| Next contest | Off | — | |

Quiet hours: 23:00–07:00, dim, **keep the rotation**, and never clock-only while WSJT-X is active. Chime volume
about 30. Brightness at the values Rob chose on the bench.

With WSJT-X off this is a six-screen pass of about 70 s with the clock up for 30 s of it: a calm desk clock with
weather, sky and band conditions that becomes a station display when he sits down to operate.

### Questions for Bob

1. **Do you hunt Parks on the Air, or chase DX for awards (DXCC, WAS, grids)?** Yes to either: turn on that spot
   screen and start a watch list with him. No: leave both off.
2. **Do you check into any regular nets?** If yes, enter them together (name, day, time, frequency). If no, the
   net screens stay invisible.
3. **Where do you keep your log, and do you have a QRZ XML subscription or use LoTW?** Decides whether the
   count stays manual or gets a real source, and whether a confirmations screen is worth building.
4. **When you plan an imaging night, what do you check, and what would make you say no?** (Cloud only? Moon?
   Wind? A seeing forecast?) Decides which of the Night sky additions matter, and his cloud limit.

Optional fifth, after a week of use: **Is there a sound or a screen you would rather it did not make?** The answer
is the real default.
