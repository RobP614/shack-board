// Native tests for the WSJT-X protocol (core/wsjtx): the QDataStream reader, every parsed message type from
// hand-built packets (a C++ builder written from NetworkMessage.hpp) and from the golden captures constructed by
// tools/gen_wsjtx_captures.py (Python, written separately), older/newer field sets, malformed / oversized / truncated
// datagrams (fuzz-style: every truncation, random bytes, random mutations; nothing may crash or read past the end),
// the FT8 message parser and decode classes, bands, and the state (active, transmitting, clients, decode ring,
// CALLING YOU and LOGGED events, /api/status JSON).
#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <string>
#include <vector>

#include "../gen/wsjtx_captures.h"
#include "../wsjtx_builder.h"
#include "core/settings.h"
#include "core/wsjtx.h"

void setUp() {}
void tearDown() {}

static Settings settingsWith(const char *json) {
  SettingsStore st;
  if (json) {
    const SettingsStore::ApplyResult r = st.post(json, strlen(json));
    TEST_ASSERT_TRUE_MESSAGE(r.ok, json);
  }
  return st.get();
}

static WsjtxParse parse(const Buf &b, WsjtxMessage &m) { return wsjtxParse(b.data(), b.size(), m); }

// ---------------------------------------------------------------- reader
static void test_reader_primitives() {
  const uint8_t raw[] = {0xAD, 0xBC, 0xCB, 0xDA, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0xFF};
  QdsReader r(raw, sizeof raw);
  TEST_ASSERT_EQUAL_HEX32(0xADBCCBDA, r.u32());
  TEST_ASSERT_EQUAL_HEX64(0x0102030405060708ull, r.u64());
  TEST_ASSERT_TRUE(r.boolean());
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL(0, (int)r.remaining());
  TEST_ASSERT_EQUAL(0, r.u8());   // past the end: 0 and not ok
  TEST_ASSERT_FALSE(r.ok());
  TEST_ASSERT_EQUAL(0, (int)r.u32());   // stays failed

  Buf d;
  d.f64(-0.25).i32(-12);
  QdsReader r2(d.data(), d.size());
  TEST_ASSERT_TRUE(r2.f64() == -0.25);
  TEST_ASSERT_EQUAL(-12, r2.i32());

  // utf8: null, empty, cut to the buffer at a character boundary, longer than the datagram
  Buf s;
  s.str(nullptr).str("").str("K\xC3\x89K").str("ABCDEFGH");
  QdsReader r3(s.data(), s.size());
  char out[4];
  bool isNull = false;
  TEST_ASSERT_TRUE(r3.utf8(out, sizeof out, &isNull));
  TEST_ASSERT_TRUE(isNull);
  TEST_ASSERT_EQUAL_STRING("", out);
  TEST_ASSERT_TRUE(r3.utf8(out, sizeof out, &isNull));
  TEST_ASSERT_FALSE(isNull);
  TEST_ASSERT_EQUAL_STRING("", out);
  TEST_ASSERT_TRUE(r3.utf8(out, 3, nullptr));   // room for 2 bytes: "K" + half of an E-acute -> "K"
  TEST_ASSERT_EQUAL_STRING("K", out);
  TEST_ASSERT_TRUE(r3.utf8(out, sizeof out));   // cut to 3 bytes, the rest skipped
  TEST_ASSERT_EQUAL_STRING("ABC", out);
  TEST_ASSERT_EQUAL(0, (int)r3.remaining());
  Buf big;
  big.u32(0x7FFFFFFF).u8('A');   // claims 2 GB
  QdsReader r4(big.data(), big.size());
  char o2[8] = "x";
  TEST_ASSERT_FALSE(r4.utf8(o2, sizeof o2));
  TEST_ASSERT_EQUAL_STRING("", o2);
  TEST_ASSERT_FALSE(r4.ok());
  Buf maxlen;
  maxlen.u32(0xFFFFFFFE);
  QdsReader r5(maxlen.data(), maxlen.size());
  TEST_ASSERT_FALSE(r5.utf8(o2, sizeof o2));

  // QDateTime: UTC, offset, time zone (Qt 5 "OffsetFromUtc" form), invalid
  Buf t;
  t.dt(2461382, 77760000, 1);                  // 2026-12-07 21:36:00 UTC
  t.dt(2461382, 77760000, 2).i32(-18000);      // ... at UTC-5
  QdsReader r6(t.data(), t.size());
  QDateTimeV v;
  TEST_ASSERT_TRUE(readQDateTime(r6, v));
  TEST_ASSERT_TRUE(v.valid);
  TEST_ASSERT_EQUAL_INT64(1796679360, v.epoch());
  TEST_ASSERT_TRUE(readQDateTime(r6, v));
  TEST_ASSERT_EQUAL_INT64(1796679360 + 18000, v.epoch());
  Buf tz;
  auto qstr = [&](const char *a) {
    tz.u32((uint32_t)(2 * strlen(a)));
    for (const char *p = a; *p; p++) tz.u8(0).u8((uint8_t)*p);
  };
  tz.i64(2461382).u32(0).u8(3);
  qstr("OffsetFromUtc");
  qstr("UTC+01:00");
  tz.i32(3600);
  qstr("UTC+01:00");
  qstr("UTC+01:00");
  tz.i32(0);
  qstr("");
  tz.u32(0xAABBCCDD);
  QdsReader r7(tz.data(), tz.size());
  TEST_ASSERT_TRUE(readQDateTime(r7, v));
  TEST_ASSERT_EQUAL(2, v.spec);
  TEST_ASSERT_EQUAL(3600, v.offsetS);
  TEST_ASSERT_EQUAL_HEX32(0xAABBCCDD, r7.u32());   // the whole time zone was consumed
  Buf inv;
  inv.i64(INT64_MIN).u32(0xFFFFFFFFu).u8(1);
  QdsReader r8(inv.data(), inv.size());
  TEST_ASSERT_TRUE(readQDateTime(r8, v));
  TEST_ASSERT_FALSE(v.valid);
  TEST_ASSERT_EQUAL_INT64(0, v.epoch());
}

// ---------------------------------------------------------------- hand-built packets
static void test_parse_hand_built() {
  WsjtxMessage m;
  Buf hb = hdr(WSJTX_HEARTBEAT);
  hb.u32(3).str("2.7.0").str("b4f9a4");
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parse(hb, m));
  TEST_ASSERT_EQUAL(3u, m.schema);
  TEST_ASSERT_EQUAL_STRING("WSJT-X", m.id);
  TEST_ASSERT_EQUAL(3u, m.hb.maxSchema);
  TEST_ASSERT_EQUAL_STRING("2.7.0", m.hb.version);
  Buf hb2 = hdr(WSJTX_HEARTBEAT, "WSJT-X", 2);   // schema 2, no "Maximum schema" field
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parse(hb2, m));
  TEST_ASSERT_EQUAL(2u, m.hb.maxSchema);

  Buf st = statusPkt("WSJT-X - FT991A", 14074000, "FT8", true, "K9ABC");
  st.u32(0xDEADBEEF);   // a field from a future WSJT-X: ignored
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parse(st, m));
  TEST_ASSERT_EQUAL_STRING("WSJT-X - FT991A", m.id);
  TEST_ASSERT_EQUAL_UINT64(14074000, m.st.dialHz);
  TEST_ASSERT_EQUAL_STRING("FT8", m.st.mode);
  TEST_ASSERT_EQUAL_STRING("K9ABC", m.st.dxCall);
  TEST_ASSERT_TRUE(m.st.txEnabled && m.st.transmitting && !m.st.decoding);
  TEST_ASSERT_EQUAL_STRING("W2MXL", m.st.deCall);
  TEST_ASSERT_EQUAL_STRING("FN20", m.st.deGrid);
  TEST_ASSERT_EQUAL(15u, m.st.trPeriod);
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFF, m.st.freqTolerance);
  TEST_ASSERT_EQUAL_STRING("Default", m.st.configName);
  TEST_ASSERT_EQUAL_STRING("CQ W2MXL FN20", m.st.txMessage);
  TEST_ASSERT_EQUAL(21, m.st.fields);

  Buf dec = decodePkt("CQ DX EA8AB IL18", 3);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parse(dec, m));
  TEST_ASSERT_TRUE(m.dec.isNew);
  TEST_ASSERT_EQUAL(77655000u, m.dec.timeMs);
  TEST_ASSERT_EQUAL(3, m.dec.snr);
  TEST_ASSERT_TRUE(fabs(m.dec.dt - 0.2) < 1e-9);
  TEST_ASSERT_EQUAL(1234u, m.dec.df);
  TEST_ASSERT_EQUAL_STRING("~", m.dec.mode);
  TEST_ASSERT_EQUAL_STRING("CQ DX EA8AB IL18", m.dec.message);
  TEST_ASSERT_FALSE(m.dec.lowConfidence || m.dec.offAir);

  Buf lg = hdr(WSJTX_QSO_LOGGED);
  lg.dt(2461382, 77760000).str("K9ABC").str("EN52").u64(14075500).str("FT8").str("-07").str("-12").str("100").str("")
      .str("BOB").dt(2461382, 77640000).str("").str("W2MXL").str("FN20").str("").str("").str("");
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parse(lg, m));
  TEST_ASSERT_EQUAL_STRING("K9ABC", m.log.dxCall);
  TEST_ASSERT_EQUAL_STRING("EN52", m.log.dxGrid);
  TEST_ASSERT_EQUAL_UINT64(14075500, m.log.txHz);
  TEST_ASSERT_EQUAL_STRING("BOB", m.log.name);
  TEST_ASSERT_EQUAL_INT64(1796679360, m.log.timeOff.epoch());
  TEST_ASSERT_EQUAL_INT64(1796679240, m.log.timeOn.epoch());
  TEST_ASSERT_EQUAL_STRING("W2MXL", m.log.myCall);
  TEST_ASSERT_EQUAL(17, m.log.fields);

  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parse(hdr(WSJTX_CLOSE), m));
  TEST_ASSERT_EQUAL(WSJTX_CLOSE, (int)m.type);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parse(hdr(WSJTX_CLEAR), m));
  TEST_ASSERT_EQUAL(WsjtxParse::Ignored, parse(hdr(7), m));    // Replay
  TEST_ASSERT_EQUAL(WsjtxParse::Ignored, parse(hdr(12), m));   // Logged ADIF
  TEST_ASSERT_EQUAL(WsjtxParse::Ignored, parse(hdr(99), m));

  // header problems
  Buf bad = hdr(WSJTX_HEARTBEAT);
  bad.b[0] = 0xAC;
  TEST_ASSERT_EQUAL(WsjtxParse::BadMagic, parse(bad, m));
  TEST_ASSERT_EQUAL(WsjtxParse::BadSchema, parse(hdr(WSJTX_HEARTBEAT, "WSJT-X", 1), m));
  TEST_ASSERT_EQUAL(WsjtxParse::BadSchema, parse(hdr(WSJTX_HEARTBEAT, "WSJT-X", 4), m));
  TEST_ASSERT_EQUAL(WsjtxParse::Short, wsjtxParse(hb.data(), 15, m));
  TEST_ASSERT_EQUAL(WsjtxParse::Short, wsjtxParse(nullptr, 100, m));
  Buf noId;
  noId.u32(WSJTX_MAGIC).u32(3).u32(0).u32(10).u8('W');   // id says 10 bytes, 1 present
  TEST_ASSERT_EQUAL(WsjtxParse::Truncated, parse(noId, m));
  Buf longId = hdr(WSJTX_HEARTBEAT, "WSJT-X - A VERY LONG RIG NAME THAT KEEPS GOING ON");
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parse(longId, m));
  TEST_ASSERT_EQUAL(31, (int)strlen(m.id));   // cut to the buffer
}

// Older WSJT-X sends fewer Status fields; a datagram cut anywhere keeps the fields before the cut.
static void test_status_older_and_truncated() {
  const Buf full = statusPkt("WSJT-X", 7074000, "FT8", false);
  WsjtxMessage m;
  int lastFields = -1;
  bool sawOk = false;
  for (size_t n = 0; n <= full.size(); n++) {
    const WsjtxParse r = wsjtxParse(full.data(), n, m);
    TEST_ASSERT_TRUE(r == WsjtxParse::Ok || r == WsjtxParse::Short || r == WsjtxParse::Truncated);
    if (r == WsjtxParse::Ok) {
      sawOk = true;
      TEST_ASSERT_EQUAL_UINT64(7074000, m.st.dialHz);
      TEST_ASSERT_EQUAL_STRING("FT8", m.st.mode);
      TEST_ASSERT_TRUE(m.st.fields >= lastFields);   // never fewer fields from more bytes
      TEST_ASSERT_TRUE(m.st.fields >= 2 && m.st.fields <= 21);
      lastFields = m.st.fields;
      if (m.st.fields < 19) TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFF, m.st.trPeriod);   // missing = default
    }
  }
  TEST_ASSERT_TRUE(sawOk);
  TEST_ASSERT_EQUAL(21, lastFields);
  // a Decode needs everything up to the message
  const Buf d = decodePkt("CQ JA1XYZ PM95");
  int ok = 0;
  for (size_t n = 0; n <= d.size(); n++) ok += wsjtxParse(d.data(), n, m) == WsjtxParse::Ok;
  TEST_ASSERT_EQUAL(3, ok);   // + low confidence, + off air, the whole thing
}

// ---------------------------------------------------------------- golden captures (Python-constructed; real ones later)
static const WsjtxCapture *cap(const char *name) {
  for (size_t i = 0; i < WSJTX_CAPTURE_COUNT; i++)
    if (!strcmp(WSJTX_CAPTURES[i].name, name)) return &WSJTX_CAPTURES[i];
  TEST_FAIL_MESSAGE(name);
  return nullptr;
}

static WsjtxParse parseCap(const char *name, WsjtxMessage &m) {
  const WsjtxCapture *c = cap(name);
  return wsjtxParse(c->data, c->len, m);
}

static void test_golden_captures() {
  WsjtxMessage m;
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("heartbeat", m));
  TEST_ASSERT_EQUAL_STRING("b4f9a4", m.hb.revision);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("heartbeat_schema2", m));
  TEST_ASSERT_EQUAL(2u, m.schema);
  TEST_ASSERT_EQUAL(2u, m.hb.maxSchema);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("status_rx", m));
  TEST_ASSERT_EQUAL(21, m.st.fields);
  TEST_ASSERT_FALSE(m.st.transmitting);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("status_tx", m));
  TEST_ASSERT_TRUE(m.st.transmitting && m.st.txEnabled);
  TEST_ASSERT_EQUAL_STRING("K9ABC", m.st.dxCall);
  TEST_ASSERT_EQUAL_STRING("EN52", m.st.dxGrid);
  TEST_ASSERT_EQUAL_STRING("K9ABC W2MXL -07", m.st.txMessage);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("status_ft4_40m", m));
  TEST_ASSERT_EQUAL_STRING("WSJT-X - FT991A", m.id);
  TEST_ASSERT_EQUAL_UINT64(7047500, m.st.dialHz);
  TEST_ASSERT_EQUAL_STRING("FT4", m.st.mode);
  TEST_ASSERT_EQUAL(7u, m.st.trPeriod);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("status_v16", m));
  TEST_ASSERT_EQUAL(8, m.st.fields);
  TEST_ASSERT_TRUE(m.st.decoding);
  TEST_ASSERT_EQUAL_STRING("", m.st.deCall);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("status_v17", m));
  TEST_ASSERT_EQUAL(13, m.st.fields);
  TEST_ASSERT_EQUAL_STRING("IL18", m.st.dxGrid);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("decode_cq", m));
  TEST_ASSERT_EQUAL(-12, m.dec.snr);
  TEST_ASSERT_EQUAL(1204u, m.dec.df);
  TEST_ASSERT_TRUE(fabs(m.dec.dt - 0.3) < 1e-9);
  TEST_ASSERT_EQUAL((21 * 3600 + 34 * 60 + 15) * 1000u, m.dec.timeMs);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("decode_lowconf", m));
  TEST_ASSERT_TRUE(m.dec.lowConfidence);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("decode_old", m));
  TEST_ASSERT_EQUAL_STRING("K1ABC W9XYZ R-07", m.dec.message);
  TEST_ASSERT_FALSE(m.dec.offAir);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("decode_replay", m));
  TEST_ASSERT_FALSE(m.dec.isNew);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("decode_utf8", m));
  TEST_ASSERT_EQUAL_STRING("TNX 73 GL \xC3\x89RIC", m.dec.message);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("qso_logged", m));
  TEST_ASSERT_EQUAL_STRING("K9ABC", m.log.dxCall);
  TEST_ASSERT_EQUAL_STRING("BOB", m.log.name);
  TEST_ASSERT_EQUAL_INT64(1796679360, m.log.timeOff.epoch());
  TEST_ASSERT_EQUAL(17, m.log.fields);
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("clear", m));
  TEST_ASSERT_EQUAL(WsjtxParse::Ignored, parseCap("reply_ignored", m));
  TEST_ASSERT_EQUAL(WsjtxParse::Ignored, parseCap("wspr_ignored", m));
  TEST_ASSERT_EQUAL(WsjtxParse::Ignored, parseCap("adif_ignored", m));
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, parseCap("close", m));

  // every datagram of every capture file (real captures from Rob's WSJT-X land here too) parses or is ignored
  int seen = 0;
  for (size_t i = 0; i < WSJTX_CAPTURE_COUNT; i++) {
    const WsjtxCapture &c = WSJTX_CAPTURES[i];
    const WsjtxParse r = wsjtxParse(c.data, c.len, m);
    char msg[96];
    snprintf(msg, sizeof msg, "%s #%u: %s", c.file, (unsigned)i, wsjtxParseName(r));
    TEST_ASSERT_TRUE_MESSAGE(r == WsjtxParse::Ok || r == WsjtxParse::Ignored, msg);
    if (r == WsjtxParse::Ok && m.type == WSJTX_STATUS) TEST_ASSERT_TRUE_MESSAGE(m.st.dialHz > 0 && m.st.mode[0], msg);
    if (r == WsjtxParse::Ok && m.type == WSJTX_DECODE) TEST_ASSERT_TRUE_MESSAGE(m.dec.message[0] != 0, msg);
    seen++;
  }
  TEST_ASSERT_TRUE(seen >= 19);
}

// ---------------------------------------------------------------- fuzz
static uint32_t rng = 12345;
static uint32_t rnd() {
  rng ^= rng << 13;
  rng ^= rng >> 17;
  rng ^= rng << 5;
  return rng;
}

static int fuzzOne(WsjtxState &st, const Settings &s, const uint8_t *p, size_t n, uint32_t t) {
  // a copy in an exactly-sized heap block, so an over-read would land outside it (and under ASan, fail loudly)
  std::vector<uint8_t> exact(p, p + n);
  WsjtxMessage m;
  const WsjtxParse r = wsjtxParse(n ? exact.data() : nullptr, n, m);
  TEST_ASSERT_TRUE((int)r <= (int)WsjtxParse::Truncated);
  TEST_ASSERT_TRUE(strlen(m.id) < sizeof m.id);
  TEST_ASSERT_TRUE(strlen(m.st.mode) < sizeof m.st.mode && strlen(m.dec.message) < sizeof m.dec.message);
  st.packet(n ? exact.data() : nullptr, n, t, s);
  return r == WsjtxParse::Ok;
}

static void test_fuzz_truncated_random_mutated() {
  const Settings s = settingsWith("{\"wsjtx\":{\"watchDxcc\":[\"JA\"],\"watchGrids\":[\"IL\"]}}");
  WsjtxState st;
  std::vector<std::vector<uint8_t>> seeds;
  for (size_t i = 0; i < WSJTX_CAPTURE_COUNT; i++)
    seeds.emplace_back(WSJTX_CAPTURES[i].data, WSJTX_CAPTURES[i].data + WSJTX_CAPTURES[i].len);
  seeds.push_back(statusPkt("WSJT-X", 14074000, "FT8", true).b);
  seeds.push_back(decodePkt("K1ABC RR73; W9XYZ <KH1/KH7Z> -08").b);
  int runs = 0, oks = 0;
  uint32_t t = 1000;
  // 1. every truncation of every seed
  for (const auto &sd : seeds)
    for (size_t n = 0; n <= sd.size(); n++, runs++) oks += fuzzOne(st, s, sd.data(), n, t += 7);
  // 2. random bytes, random lengths (some with a valid header so the field code runs)
  for (int i = 0; i < 4000; i++, runs++) {
    std::vector<uint8_t> b(rnd() % 300);
    for (uint8_t &x : b) x = (uint8_t)rnd();
    if (i % 2 && b.size() >= 12) {
      const Buf h = hdr(rnd() % 8);
      memcpy(b.data(), h.data(), 12);
    }
    oks += fuzzOne(st, s, b.data(), b.size(), t += 7);
  }
  // 3. mutations of valid datagrams: bit flips, byte overwrites, lengths set to huge or off-by-one values
  for (int i = 0; i < 6000; i++, runs++) {
    std::vector<uint8_t> b = seeds[rnd() % seeds.size()];
    const int edits = 1 + rnd() % 4;
    for (int e = 0; e < edits && !b.empty(); e++) {
      const size_t at = 12 + rnd() % (b.size() > 12 ? b.size() - 12 : 1);
      if (at >= b.size()) continue;
      switch (rnd() % 4) {
        case 0: b[at] ^= (uint8_t)(1u << (rnd() % 8)); break;
        case 1: b[at] = (uint8_t)rnd(); break;
        case 2:
          if (at + 4 <= b.size()) {
            const uint32_t v = rnd() % 3 == 0 ? 0xFFFFFFFFu : rnd() % 2 ? 0x7FFFFFFFu : (uint32_t)(b.size() - at);
            for (int k = 0; k < 4; k++) b[at + k] = (uint8_t)(v >> (24 - 8 * k));
          }
          break;
        default: b.resize(at); break;
      }
    }
    oks += fuzzOne(st, s, b.data(), b.size(), t += 7);
  }
  // 4. oversized: a valid Status padded past WSJTX_MAX_PACKET still parses (the HAL drops these before the queue)
  std::vector<uint8_t> huge = statusPkt("WSJT-X", 14074000, "FT8", false).b;
  huge.resize(WSJTX_MAX_PACKET * 4, 0xEE);
  oks += fuzzOne(st, s, huge.data(), huge.size(), t += 7);
  runs++;
  char msg[80];
  snprintf(msg, sizeof msg, "%d fuzz datagrams, %d parsed", runs, oks);
  TEST_MESSAGE(msg);
  TEST_ASSERT_TRUE(runs > 10000);
  TEST_ASSERT_TRUE(oks > 100);
  // the state survived: counts are consistent and the ring is bounded
  TEST_ASSERT_TRUE(st.decodeCount() <= WSJTX_DECODES);
  TEST_ASSERT_EQUAL_UINT32(runs, st.packets);
  for (int i = 0; i < st.decodeCount(); i++) TEST_ASSERT_TRUE(strlen(st.decode(i).text) < sizeof st.decode(i).text);
}

// ---------------------------------------------------------------- FT8 message text
static void test_message_parser() {
  FtMsg m;
  parseFtMessage("CQ JA1XYZ PM95", m);
  TEST_ASSERT_EQUAL(FtKind::Cq, m.kind);
  TEST_ASSERT_EQUAL_STRING("JA1XYZ", m.from);
  TEST_ASSERT_EQUAL_STRING("PM95", m.grid);
  TEST_ASSERT_EQUAL_STRING("", m.cqMod);
  parseFtMessage("CQ DX EA8AB IL18", m);
  TEST_ASSERT_EQUAL(FtKind::Cq, m.kind);
  TEST_ASSERT_EQUAL_STRING("DX", m.cqMod);
  TEST_ASSERT_EQUAL_STRING("EA8AB", m.from);
  TEST_ASSERT_EQUAL_STRING("IL18", m.grid);
  parseFtMessage("cq pota kd9abc en61", m);   // lower case from a hand-typed message
  TEST_ASSERT_EQUAL_STRING("POTA", m.cqMod);
  TEST_ASSERT_EQUAL_STRING("KD9ABC", m.from);
  parseFtMessage("CQ 291 K1ABC FN42", m);
  TEST_ASSERT_EQUAL_STRING("291", m.cqMod);
  TEST_ASSERT_EQUAL_STRING("K1ABC", m.from);
  parseFtMessage("CQ PJ4/K1ABC", m);   // compound call, no grid
  TEST_ASSERT_EQUAL(FtKind::Cq, m.kind);
  TEST_ASSERT_EQUAL_STRING("PJ4/K1ABC", m.from);
  TEST_ASSERT_EQUAL_STRING("", m.grid);
  parseFtMessage("QRZ W9XYZ EN61", m);
  TEST_ASSERT_EQUAL(FtKind::Cq, m.kind);
  parseFtMessage("W2MXL K9ABC -12", m);
  TEST_ASSERT_EQUAL(FtKind::Std, m.kind);
  TEST_ASSERT_EQUAL_STRING("W2MXL", m.to);
  TEST_ASSERT_EQUAL_STRING("K9ABC", m.from);
  TEST_ASSERT_EQUAL_STRING("-12", m.extra);
  parseFtMessage("W2MXL K9ABC EN52", m);
  TEST_ASSERT_EQUAL_STRING("EN52", m.grid);
  parseFtMessage("K1ABC W9XYZ R-07", m);
  TEST_ASSERT_EQUAL_STRING("R-07", m.extra);
  TEST_ASSERT_EQUAL_STRING("", m.grid);
  parseFtMessage("K1ABC W9XYZ RR73", m);
  TEST_ASSERT_EQUAL_STRING("RR73", m.extra);
  TEST_ASSERT_EQUAL_STRING("", m.grid);   // RR73 is not a grid
  parseFtMessage("K1ABC W9XYZ RRR", m);
  TEST_ASSERT_EQUAL_STRING("RRR", m.extra);
  parseFtMessage("K1ABC W9XYZ 73", m);
  TEST_ASSERT_EQUAL_STRING("73", m.extra);
  parseFtMessage("<W2MXL> PJ4/K1ABC R+02", m);   // hashed call
  TEST_ASSERT_EQUAL_STRING("W2MXL", m.to);
  TEST_ASSERT_EQUAL_STRING("PJ4/K1ABC", m.from);
  parseFtMessage("W2MXL <...> RR73", m);   // unresolved hash
  TEST_ASSERT_EQUAL(FtKind::Std, m.kind);
  TEST_ASSERT_EQUAL_STRING("", m.from);
  parseFtMessage("W2MXL/P K9ABC/R R FN20", m);   // EU VHF
  TEST_ASSERT_EQUAL_STRING("W2MXL/P", m.to);
  TEST_ASSERT_EQUAL_STRING("FN20", m.grid);
  parseFtMessage("K1ABC RR73; W2MXL <KH1/KH7Z> -08", m);   // DXpedition (fox) with two stations
  TEST_ASSERT_EQUAL_STRING("K1ABC", m.to);
  TEST_ASSERT_EQUAL_STRING("W2MXL", m.to2);
  TEST_ASSERT_EQUAL_STRING("KH1/KH7Z", m.from);
  TEST_ASSERT_EQUAL_STRING("-08", m.extra);
  parseFtMessage("TNX BOB 73 GL", m);
  TEST_ASSERT_EQUAL(FtKind::Free, m.kind);
  parseFtMessage("", m);
  TEST_ASSERT_EQUAL(FtKind::Free, m.kind);
  parseFtMessage("CQ", m);
  TEST_ASSERT_EQUAL(FtKind::Free, m.kind);
  parseFtMessage("W9XYZ K1ABC 579 0013", m);   // contest exchange: kept as extra
  TEST_ASSERT_EQUAL_STRING("579 0013", m.extra);
  parseFtMessage("A B C D E F G H I J K L M N O P Q R S T", m);   // more tokens than the tokenizer holds: no crash
  TEST_ASSERT_EQUAL(FtKind::Free, m.kind);
  // calls and helpers
  TEST_ASSERT_TRUE(looksLikeCall("W2MXL") && looksLikeCall("PJ4/K1ABC") && looksLikeCall("K1ABC/P") && looksLikeCall("3D2AG"));
  TEST_ASSERT_FALSE(looksLikeCall("FN20") || looksLikeCall("RR73") || looksLikeCall("-12") || looksLikeCall("R-07") ||
                    looksLikeCall("DX") || looksLikeCall("73") || looksLikeCall("/W2MXL") || looksLikeCall(""));
  char b[16];
  baseCall("VE3/W2MXL", b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("W2MXL", b);
  baseCall("W2MXL/P", b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("W2MXL", b);
  baseCall("KH6/K1ABC/P", b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("K1ABC", b);
  TEST_ASSERT_TRUE(sameStation("W2MXL/P", "W2MXL") && sameStation("VE3/W2MXL", "W2MXL/M"));
  TEST_ASSERT_FALSE(sameStation("W2MXLA", "W2MXL") || sameStation("", "") || sameStation("W2MXL", ""));
  dxccPart("PJ4/K1ABC", b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("PJ4", b);
  dxccPart("K1ABC/P", b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("K1ABC", b);
  dxccPart("JA1XYZ", b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("JA1XYZ", b);
}

static DecodeClass cls(const char *text, const Settings &s, bool *addressed = nullptr) {
  FtMsg m;
  parseFtMessage(text, m);
  return classifyDecode(text, m, s, addressed);
}

static void test_classify() {
  const Settings plain = settingsWith(nullptr);
  bool a = false;
  TEST_ASSERT_EQUAL(DecodeClass::Cq, cls("CQ JA1XYZ PM95", plain));
  TEST_ASSERT_EQUAL(DecodeClass::Me, cls("W2MXL K9ABC -12", plain, &a));
  TEST_ASSERT_TRUE(a);
  TEST_ASSERT_EQUAL(DecodeClass::Me, cls("W2MXL/P K9ABC R-07", plain, &a));
  TEST_ASSERT_TRUE(a);
  TEST_ASSERT_EQUAL(DecodeClass::Me, cls("K1ABC RR73; W2MXL <KH1/KH7Z> -08", plain, &a));   // the fox calls him
  TEST_ASSERT_TRUE(a);
  TEST_ASSERT_EQUAL(DecodeClass::Me, cls("TNX W2MXL 73", plain, &a));   // mentioned in free text: yellow, no alert
  TEST_ASSERT_FALSE(a);
  TEST_ASSERT_EQUAL(DecodeClass::Other, cls("K9ABC W2MXL RR73", plain, &a));   // his own signal (heard by rig 2)
  TEST_ASSERT_FALSE(a);
  TEST_ASSERT_EQUAL(DecodeClass::Other, cls("CQ W2MXL FN20", plain));
  TEST_ASSERT_EQUAL(DecodeClass::Other, cls("K1ABC W9XYZ R-07", plain));
  TEST_ASSERT_EQUAL(DecodeClass::Other, cls("W2MXLA K9ABC -12", plain));   // not his call
  TEST_ASSERT_EQUAL(DecodeClass::Cq, cls("CQ DX EA8AB IL18", plain));
  const Settings w = settingsWith("{\"wsjtx\":{\"highlightCall\":\"k2mxl\",\"watchCalls\":[\"k1abc\"],"
                                  "\"watchDxcc\":[\"ea8\",\"PJ4\"],\"watchGrids\":[\"il\",\"FN31\"]}}");
  TEST_ASSERT_EQUAL_STRING("K2MXL", w.highlightCall.c_str());   // upper-cased on save
  TEST_ASSERT_EQUAL_STRING("EA8", w.watchDxcc[0].c_str());
  TEST_ASSERT_EQUAL_STRING("IL", w.watchGrids[0].c_str());
  TEST_ASSERT_EQUAL(DecodeClass::Me, cls("K2MXL N4ABC -15", w, &a));
  TEST_ASSERT_TRUE(a);
  TEST_ASSERT_EQUAL(DecodeClass::Watch, cls("CQ DX EA8AB IL18", w));        // prefix (and grid)
  TEST_ASSERT_EQUAL(DecodeClass::Watch, cls("W9XYZ K1ABC 73", w));          // watched call, any message
  TEST_ASSERT_EQUAL(DecodeClass::Watch, cls("CQ K1ABC/P FN42", w));          // its portable call too
  TEST_ASSERT_EQUAL(DecodeClass::Watch, cls("CQ PJ4/K9ABC FK52", w));        // DXCC from the prefix part
  TEST_ASSERT_EQUAL(DecodeClass::Watch, cls("CQ K2DEF FN31", w));            // grid square
  TEST_ASSERT_EQUAL(DecodeClass::Watch, cls("N4ABC VE3XYZ R IL38", w));      // grid field, EU VHF form
  TEST_ASSERT_EQUAL(DecodeClass::Cq, cls("CQ K2DEF FN32", w));
  TEST_ASSERT_EQUAL(DecodeClass::Me, cls("W2MXL EA8AB -05", w));             // calling him beats the watch list
}

static void test_bands_and_mhz() {
  TEST_ASSERT_EQUAL_STRING("160M", bandForHz(1840000));
  TEST_ASSERT_EQUAL_STRING("80M", bandForHz(3573000));
  TEST_ASSERT_EQUAL_STRING("60M", bandForHz(5357000));
  TEST_ASSERT_EQUAL_STRING("40M", bandForHz(7074000));
  TEST_ASSERT_EQUAL_STRING("30M", bandForHz(10136000));
  TEST_ASSERT_EQUAL_STRING("20M", bandForHz(14074000));
  TEST_ASSERT_EQUAL_STRING("17M", bandForHz(18100000));
  TEST_ASSERT_EQUAL_STRING("15M", bandForHz(21074000));
  TEST_ASSERT_EQUAL_STRING("12M", bandForHz(24915000));
  TEST_ASSERT_EQUAL_STRING("10M", bandForHz(28074000));
  TEST_ASSERT_EQUAL_STRING("6M", bandForHz(50313000));
  TEST_ASSERT_EQUAL_STRING("", bandForHz(144174000));
  TEST_ASSERT_EQUAL_STRING("", bandForHz(0));
  char f[16];
  formatMHz(14074000, f, sizeof f);
  TEST_ASSERT_EQUAL_STRING("14.074", f);
  formatMHz(1840000, f, sizeof f);
  TEST_ASSERT_EQUAL_STRING("1.840", f);
  formatMHz(7047500, f, sizeof f);
  TEST_ASSERT_EQUAL_STRING("7.048", f);   // rounded to the kHz
  formatMHz(144174000, f, sizeof f);
  TEST_ASSERT_EQUAL_STRING("144.174", f);
}

// ---------------------------------------------------------------- state
static void feed(WsjtxState &st, const Buf &b, uint32_t t, const Settings &s) {
  TEST_ASSERT_EQUAL(WsjtxParse::Ok, st.packet(b.data(), b.size(), t, s));
}

static void test_state_activity_and_tx() {
  const Settings s = settingsWith(nullptr);
  WsjtxState st;
  TEST_ASSERT_FALSE(st.active(0));
  TEST_ASSERT_NULL(st.current(0));
  // a decode alone does not make WSJT-X "active" (SPEC: a Status or Heartbeat)
  feed(st, decodePkt("CQ JA1XYZ PM95"), 1000, s);
  TEST_ASSERT_FALSE(st.active(1000));
  feed(st, hdr(WSJTX_HEARTBEAT), 2000, s);
  TEST_ASSERT_TRUE(st.active(2000));
  TEST_ASSERT_TRUE(st.active(31999));
  TEST_ASSERT_FALSE(st.active(32000));   // 30 s without a Status or Heartbeat
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", false), 40000, s);
  TEST_ASSERT_TRUE(st.active(40000));
  TEST_ASSERT_FALSE(st.transmitting(40000));
  TEST_ASSERT_EQUAL_STRING("20M", st.current(40000)->band);
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", true), 45000, s);
  TEST_ASSERT_TRUE(st.transmitting(45000));
  TEST_ASSERT_EQUAL_UINT32(45000, st.txSessionMs());
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", false), 57600, s);
  TEST_ASSERT_FALSE(st.transmitting(57600));
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", true), 75000, s);   // next TX period: same session
  TEST_ASSERT_EQUAL_UINT32(45000, st.txSessionMs());
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", false), 87600, s);
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", true), 150000, s);   // 62 s later: a new session (pulses again)
  TEST_ASSERT_EQUAL_UINT32(150000, st.txSessionMs());
  // WSJT-X vanishes mid-transmission (crash, cable): ON AIR ends when it goes inactive
  TEST_ASSERT_TRUE(st.transmitting(179999));
  TEST_ASSERT_FALSE(st.transmitting(180000));
  // Close: gone at once
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", true), 200000, s);
  feed(st, hdr(WSJTX_CLOSE), 201000, s);
  TEST_ASSERT_FALSE(st.active(201000));
  TEST_ASSERT_FALSE(st.transmitting(201000));

  // two rigs: the one transmitting wins, else the latest Status
  WsjtxState two;
  feed(two, statusPkt("WSJT-X - FTDX3000", 3573000, "FT8", false), 1000, s);
  feed(two, statusPkt("WSJT-X - FT991A", 7047500, "FT4", false), 2000, s);
  TEST_ASSERT_EQUAL_STRING("WSJT-X - FT991A", two.current(2000)->id);
  feed(two, statusPkt("WSJT-X - FTDX3000", 3573000, "FT8", true), 3000, s);
  TEST_ASSERT_EQUAL_STRING("WSJT-X - FTDX3000", two.current(3000)->id);
  TEST_ASSERT_EQUAL_STRING("80M", two.current(3000)->band);
  // more clients than slots: the one heard longest ago is replaced
  for (int i = 0; i < 6; i++) {
    char id[24];
    snprintf(id, sizeof id, "WSJT-X - RIG%d", i);
    feed(two, hdr(WSJTX_HEARTBEAT, id), 4000 + i, s);
  }
  int used = 0;
  for (const WsjtxClient &c : two.clients) used += c.used;
  TEST_ASSERT_EQUAL(WSJTX_CLIENTS, used);
}

// CALLING YOU stays away while he operates: any WSJT-X transmitting, or one that stopped less than 3 min ago.
static void test_calling_quiet_after_transmit() {
  const Settings s = settingsWith(nullptr);
  WsjtxState st;
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", false), 1000, s);
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", true), 15000, s);   // calls CQ
  feed(st, decodePkt("W2MXL K9ABC EN52", -7), 16000, s);             // a decode while transmitting
  TEST_ASSERT_EQUAL_UINT32(0, st.callingSeq);
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", false, "", false), 27600, s);   // stops, Enable TX off
  feed(st, decodePkt("W2MXL N4ABC EM73", -9), 29500, s);
  feed(st, decodePkt("W2MXL VE3XYZ FN03", -9), 27600 + WSJTX_CALLING_QUIET_MS - 1, s);
  TEST_ASSERT_EQUAL_UINT32(0, st.callingSeq);
  TEST_ASSERT_EQUAL(DecodeClass::Me, st.decode(st.decodeCount() - 1).cls);   // still listed (yellow) in decodes
  feed(st, decodePkt("W2MXL W9XYZ EN61", -9), 27600 + WSJTX_CALLING_QUIET_MS, s);   // 3 min after: alerts
  TEST_ASSERT_EQUAL_UINT32(1, st.callingSeq);
  TEST_ASSERT_EQUAL_STRING("W9XYZ", st.callingCall);
  // a second rig transmitting blocks it too, whichever rig decoded the call
  feed(st, statusPkt("RIG2", 7074000, "FT8", true), 300000, s);
  feed(st, decodePkt("W2MXL K1ABC FN42", -9), 301000, s);
  TEST_ASSERT_EQUAL_UINT32(1, st.callingSeq);
  // a rig that went silent mid-transmit (no Close) counts as stopped at its last packet
  feed(st, decodePkt("W2MXL K1ABC FN42", -9), 300000 + WSJTX_CALLING_QUIET_MS, s);
  TEST_ASSERT_EQUAL_UINT32(2, st.callingSeq);
}

static void test_state_decodes_and_events() {
  const Settings s = settingsWith(nullptr);
  WsjtxState st;
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", false), 1000, s);
  feed(st, decodePkt("CQ JA1XYZ PM95", -12), 2000, s);
  TEST_ASSERT_EQUAL(1, st.decodeCount());
  TEST_ASSERT_EQUAL(DecodeClass::Cq, st.decode(0).cls);
  TEST_ASSERT_EQUAL_STRING("20M", st.decode(0).band);
  TEST_ASSERT_EQUAL(-12, st.decode(0).snr);
  TEST_ASSERT_EQUAL_INT64(500, st.lastDecodeAgeMs(2500));
  // replayed decodes (New = false) are not added
  feed(st, decodePkt("CQ K2DEF FN31", -4, "WSJT-X", false), 2100, s);
  TEST_ASSERT_EQUAL(1, st.decodeCount());
  // CALLING YOU: a decode to him from someone he is not working
  TEST_ASSERT_EQUAL_UINT32(0, st.callingSeq);
  feed(st, decodePkt("W2MXL K9ABC EN52", -7), 3000, s);
  TEST_ASSERT_EQUAL_UINT32(1, st.callingSeq);
  TEST_ASSERT_EQUAL_STRING("K9ABC", st.callingCall);
  TEST_ASSERT_EQUAL(-7, st.callingSnr);
  TEST_ASSERT_EQUAL_UINT32(3000, st.callingMs);
  TEST_ASSERT_EQUAL(DecodeClass::Me, st.decode(1).cls);
  // the same station again within 2 min: no new alert
  feed(st, decodePkt("W2MXL K9ABC EN52", -8), 18000, s);
  TEST_ASSERT_EQUAL_UINT32(1, st.callingSeq);
  // he answers (DX call = K9ABC): K9ABC's replies never alert
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", false, "K9ABC"), 19000, s);
  feed(st, decodePkt("W2MXL K9ABC R-12", -6), 200000, s);
  TEST_ASSERT_EQUAL_UINT32(1, st.callingSeq);
  // a second station calling meanwhile does
  feed(st, decodePkt("W2MXL N4ABC EM73", -11), 201000, s);
  TEST_ASSERT_EQUAL_UINT32(2, st.callingSeq);
  TEST_ASSERT_EQUAL_STRING("N4ABC", st.callingCall);
  // doubtful and played-back decodes do not alert
  feed(st, decodePkt("W2MXL VE3XYZ FN03", -20, "WSJT-X", true, true), 202000, s);
  feed(st, decodePkt("W2MXL VE3ABC FN03", -20, "WSJT-X", true, false, true), 203000, s);
  TEST_ASSERT_EQUAL_UINT32(2, st.callingSeq);
  // QSO Logged
  Buf lg = hdr(WSJTX_QSO_LOGGED);
  lg.dt(2461382, 77760000).str("k9abc").str("EN52").u64(14075500).str("FT8");   // older: fewer fields
  feed(st, lg, 210000, s);
  TEST_ASSERT_EQUAL_UINT32(1, st.loggedSeq);
  TEST_ASSERT_EQUAL_UINT32(1, st.loggedCount);
  TEST_ASSERT_EQUAL_STRING("K9ABC", st.logged.call);
  TEST_ASSERT_EQUAL_STRING("20M", st.logged.band);
  TEST_ASSERT_EQUAL_UINT32(210000, st.logged.ms);
  // ring: 40 newest kept, oldest first
  for (int i = 0; i < 45; i++) {
    char msg[32];
    snprintf(msg, sizeof msg, "CQ K%dABC FN42", i);
    feed(st, decodePkt(msg, -i), 220000 + i, s);
  }
  TEST_ASSERT_EQUAL(WSJTX_DECODES, st.decodeCount());
  TEST_ASSERT_EQUAL_STRING("CQ K5ABC FN42", st.decode(0).text);
  TEST_ASSERT_EQUAL_STRING("CQ K44ABC FN42", st.decode(WSJTX_DECODES - 1).text);
  // Clear from another client leaves these; from this client empties the ring
  feed(st, hdr(WSJTX_HEARTBEAT, "WSJT-X - FT991A"), 230000, s);
  feed(st, decodePkt("CQ W5ABC EM12", -3, "WSJT-X - FT991A"), 230001, s);
  feed(st, hdr(WSJTX_CLEAR), 230002, s);
  TEST_ASSERT_EQUAL(1, st.decodeCount());
  TEST_ASSERT_EQUAL_STRING("CQ W5ABC EM12", st.decode(0).text);
  // bad packets are counted, not applied
  const uint8_t junk[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
  TEST_ASSERT_EQUAL(WsjtxParse::BadMagic, st.packet(junk, sizeof junk, 240000, s));
  TEST_ASSERT_EQUAL_UINT32(1, st.bad);
  st.reset();
  TEST_ASSERT_EQUAL(0, st.decodeCount());
  TEST_ASSERT_EQUAL_UINT32(0, st.packets);
}

static void test_status_json() {
  const Settings s = settingsWith(nullptr);
  WsjtxState st;
  JsonDocument d;
  deserializeJson(d, wsjtxStatusJson(s, st, 0, ""));
  TEST_ASSERT_TRUE(d["enabled"].as<bool>());
  TEST_ASSERT_FALSE(d["active"].as<bool>());
  TEST_ASSERT_TRUE(d["lastDecodeAgeS"].isNull());
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", true), 1000, s);
  feed(st, decodePkt("CQ JA1XYZ PM95"), 2000, s);
  deserializeJson(d, wsjtxStatusJson(s, st, 14000, "224.0.0.1:2237"));
  TEST_ASSERT_TRUE(d["active"].as<bool>());
  TEST_ASSERT_TRUE(d["transmitting"].as<bool>());
  TEST_ASSERT_TRUE(d["txEnabled"].as<bool>());
  TEST_ASSERT_TRUE(d["onAir"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("FT8", d["mode"]);
  TEST_ASSERT_EQUAL_STRING("20M", d["band"]);
  TEST_ASSERT_EQUAL_STRING("224.0.0.1:2237", d["listen"]);
  TEST_ASSERT_EQUAL(14074000, d["dialHz"].as<long>());
  TEST_ASSERT_EQUAL(12, d["lastDecodeAgeS"].as<int>());
  TEST_ASSERT_EQUAL(2, d["packets"].as<int>());
  feed(st, statusPkt("WSJT-X", 14074000, "FT8", false, "", false), 15000, s);   // Halt Tx: off the air at once
  deserializeJson(d, wsjtxStatusJson(s, st, 15000, ""));
  TEST_ASSERT_FALSE(d["transmitting"].as<bool>());
  TEST_ASSERT_FALSE(d["txEnabled"].as<bool>());
  TEST_ASSERT_FALSE(d["onAir"].as<bool>());
}

static void test_wsjtx_settings() {
  const Settings def = settingsWith(nullptr);
  TEST_ASSERT_TRUE(def.wsjtxEnabled);
  TEST_ASSERT_FALSE(def.wsjtxUnicast);
  TEST_ASSERT_EQUAL_STRING("224.0.0.1", def.wsjtxAddr.c_str());
  TEST_ASSERT_EQUAL(2237, def.wsjtxPort);
  TEST_ASSERT_FALSE(def.compactDecodes);
  const Settings u = settingsWith("{\"wsjtx\":{\"mode\":\"unicast\",\"port\":2238,\"compactDecodes\":true,"
                                  "\"addr\":\"239.255.0.1\"}}");
  TEST_ASSERT_TRUE(u.wsjtxUnicast && u.compactDecodes);
  TEST_ASSERT_EQUAL(2238, u.wsjtxPort);
  TEST_ASSERT_EQUAL_STRING("239.255.0.1", u.wsjtxAddr.c_str());
  // bad values: all-or-nothing, each with a message on its own key
  const char *bad[] = {"{\"wsjtx\":{\"addr\":\"192.168.1.5\"}}",          // not a multicast group
                       "{\"wsjtx\":{\"addr\":\"224.0.0.256\"}}",
                       "{\"wsjtx\":{\"port\":80}}",
                       "{\"wsjtx\":{\"port\":70000}}",
                       "{\"wsjtx\":{\"mode\":\"broadcast\"}}",
                       "{\"wsjtx\":{\"highlightCall\":\"W2 MXL\"}}",
                       "{\"wsjtx\":{\"watchCalls\":[\"X\"]}}",
                       "{\"wsjtx\":{\"watchDxcc\":[\"JA-1\"]}}",
                       "{\"wsjtx\":{\"watchDxcc\":[\"TOOLONG\"]}}",
                       "{\"wsjtx\":{\"watchGrids\":[\"FN2\"]}}",
                       "{\"wsjtx\":{\"watchGrids\":[\"ZZ00\"]}}",
                       "{\"wsjtx\":{\"enabled\":\"yes\"}}"};
  for (const char *j : bad) {
    SettingsStore st;
    const SettingsStore::ApplyResult r = st.post(j, strlen(j));
    TEST_ASSERT_FALSE_MESSAGE(r.ok, j);
    TEST_ASSERT_EQUAL_MESSAGE(1, (int)r.errors.size(), j);
    TEST_ASSERT_TRUE_MESSAGE(r.errors[0].key.compare(0, 6, "wsjtx.") == 0, j);
  }
  // a bad file value falls back to the default for that key only
  SettingsStore st;
  const char *file = "{\"v\":1,\"wsjtx\":{\"port\":1,\"watchGrids\":[\"fn20\"]}}";
  const SettingsStore::LoadResult lr = st.load(file, strlen(file));
  TEST_ASSERT_FALSE(lr.parseError);
  TEST_ASSERT_EQUAL(2237, st.get().wsjtxPort);
  TEST_ASSERT_EQUAL_STRING("FN20", st.get().watchGrids[0].c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_reader_primitives);
  RUN_TEST(test_parse_hand_built);
  RUN_TEST(test_status_older_and_truncated);
  RUN_TEST(test_golden_captures);
  RUN_TEST(test_fuzz_truncated_random_mutated);
  RUN_TEST(test_message_parser);
  RUN_TEST(test_classify);
  RUN_TEST(test_bands_and_mhz);
  RUN_TEST(test_state_activity_and_tx);
  RUN_TEST(test_state_decodes_and_events);
  RUN_TEST(test_calling_quiet_after_transmit);
  RUN_TEST(test_status_json);
  RUN_TEST(test_wsjtx_settings);
  return UNITY_END();
}
