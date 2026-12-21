// WSJT-X UDP protocol and state (wsjtx.h has the protocol summary and its source).
#include "wsjtx.h"

#include <ArduinoJson.h>
#include "json_alloc.h"
#include <stdio.h>
#include <string.h>

#include "astro.h"
#include "settings.h"

// ---------------------------------------------------------------- reader
bool QdsReader::need(size_t n) {
  if (!ok_ || n > n_ - pos_) {   // n_ >= pos_ always, so no overflow
    ok_ = false;
    return false;
  }
  return true;
}

uint8_t QdsReader::u8() { return need(1) ? p_[pos_++] : 0; }

uint32_t QdsReader::u32() {
  if (!need(4)) return 0;
  const uint8_t *b = p_ + pos_;
  pos_ += 4;
  return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
}

uint64_t QdsReader::u64() {
  if (!need(8)) return 0;
  const uint64_t hi = u32();
  return (hi << 32) | u32();
}

double QdsReader::f64() {
  const uint64_t bits = u64();
  double d;
  memcpy(&d, &bits, sizeof d);   // IEEE 754 on every target we build for
  return ok_ ? d : 0.0;
}

bool QdsReader::skip(size_t n) {
  if (!need(n)) return false;
  pos_ += n;
  return true;
}

bool QdsReader::utf8(char *out, size_t cap, bool *isNull) {
  if (cap) out[0] = 0;
  if (isNull) *isNull = false;
  const uint32_t len = u32();
  if (!ok_) return false;
  if (len == 0xFFFFFFFFu) {
    if (isNull) *isNull = true;
    return true;
  }
  if (!need(len)) return false;
  if (cap) {
    size_t k = len < cap - 1 ? len : cap - 1;
    if (k < len)   // cut: do not split a UTF-8 character (the first byte left out must not be a continuation byte)
      while (k > 0 && (p_[pos_ + k] & 0xC0) == 0x80) k--;
    memcpy(out, p_ + pos_, k);
    out[k] = 0;
  }
  pos_ += len;
  return true;
}

bool QdsReader::qstringEquals(const char *ascii) {
  const uint32_t len = u32();
  if (!ok_ || len == 0xFFFFFFFFu) return false;
  if (!need(len)) return false;
  bool eq = ascii && len == 2 * strlen(ascii);
  for (uint32_t i = 0; eq && i < len / 2; i++) eq = p_[pos_ + 2 * i] == 0 && p_[pos_ + 2 * i + 1] == (uint8_t)ascii[i];
  pos_ += len;
  return eq;
}

int64_t QDateTimeV::epoch() const {
  if (!valid) return 0;
  return (julianDay - 2440588) * 86400 + ms / 1000 - (spec == 2 ? offsetS : 0);
}

bool readQDateTime(QdsReader &r, QDateTimeV &out) {
  out = QDateTimeV();
  out.julianDay = r.i64();
  out.ms = r.u32();
  out.spec = r.u8();
  if (out.spec == 2) {
    out.offsetS = r.i32();
  } else if (out.spec == 3) {   // QTimeZone (Qt 5): an id, or "OffsetFromUtc" + id, offset, name, abbreviation, country, comment
    if (r.qstringEquals("OffsetFromUtc")) {
      r.qstringEquals(nullptr);
      out.offsetS = r.i32();
      r.qstringEquals(nullptr);
      r.qstringEquals(nullptr);
      r.i32();
      r.qstringEquals(nullptr);
      out.spec = 2;
    }
  }
  if (!r.ok()) return false;
  out.valid = out.julianDay > 0 && out.julianDay < 100000000 && out.ms < 86400000u;
  return true;
}

// ---------------------------------------------------------------- messages
const char *wsjtxParseName(WsjtxParse p) {
  switch (p) {
    case WsjtxParse::Ok: return "ok";
    case WsjtxParse::Ignored: return "ignored";
    case WsjtxParse::Short: return "too short";
    case WsjtxParse::BadMagic: return "not WSJT-X";
    case WsjtxParse::BadSchema: return "unknown schema";
    case WsjtxParse::Truncated: return "cut short";
  }
  return "?";
}

// Optional trailing fields: assigned (and counted) only when the read succeeded.
namespace {
struct Fields {
  QdsReader &r;
  int &n;
  template <typename T>
  void num(T &dst, T v) {
    if (r.ok()) {
      dst = v;
      n++;
    }
  }
  template <size_t N>
  void str(char (&dst)[N]) {
    char tmp[N];
    r.utf8(tmp, N);
    if (r.ok()) {
      memcpy(dst, tmp, N);
      n++;
    }
  }
  void dt(QDateTimeV &dst) {
    QDateTimeV v;
    if (readQDateTime(r, v)) {
      dst = v;
      n++;
    }
  }
};
}   // namespace

WsjtxParse wsjtxParse(const uint8_t *p, size_t n, WsjtxMessage &out) {
  out = WsjtxMessage();
  if (!p || n < 16) return WsjtxParse::Short;   // magic + schema + type + id length
  QdsReader r(p, n);
  if (r.u32() != WSJTX_MAGIC) return WsjtxParse::BadMagic;
  out.schema = r.u32();
  if (out.schema < 2 || out.schema > 3) return WsjtxParse::BadSchema;
  out.type = r.u32();
  switch (out.type) {
    case WSJTX_HEARTBEAT: case WSJTX_STATUS: case WSJTX_DECODE: case WSJTX_CLEAR: case WSJTX_QSO_LOGGED:
    case WSJTX_CLOSE: break;
    default: return WsjtxParse::Ignored;
  }
  if (!r.utf8(out.id, sizeof out.id)) return WsjtxParse::Truncated;
  switch (out.type) {
    case WSJTX_HEARTBEAT: {
      int k = 0;
      Fields f{r, k};
      f.num(out.hb.maxSchema, r.u32());
      f.str(out.hb.version);
      f.str(out.hb.revision);
      return WsjtxParse::Ok;   // a bare heartbeat (id only) is a schema-2 one
    }
    case WSJTX_STATUS: {
      WsjtxStatus &s = out.st;
      Fields f{r, s.fields};
      f.num(s.dialHz, r.u64());
      f.str(s.mode);
      if (s.fields < 2) return WsjtxParse::Truncated;
      f.str(s.dxCall);
      f.str(s.report);
      f.str(s.txMode);
      f.num(s.txEnabled, r.boolean());
      f.num(s.transmitting, r.boolean());
      f.num(s.decoding, r.boolean());
      f.num(s.rxDf, r.u32());
      f.num(s.txDf, r.u32());
      f.str(s.deCall);
      f.str(s.deGrid);
      f.str(s.dxGrid);
      f.num(s.txWatchdog, r.boolean());
      f.str(s.subMode);
      f.num(s.fastMode, r.boolean());
      f.num(s.specialOp, r.u8());
      f.num(s.freqTolerance, r.u32());
      f.num(s.trPeriod, r.u32());
      f.str(s.configName);
      f.str(s.txMessage);
      return WsjtxParse::Ok;
    }
    case WSJTX_DECODE: {
      WsjtxDecode &d = out.dec;
      int k = 0;
      Fields f{r, k};
      f.num(d.isNew, r.boolean());
      f.num(d.timeMs, r.u32());
      f.num(d.snr, r.i32());
      f.num(d.dt, r.f64());
      f.num(d.df, r.u32());
      f.str(d.mode);
      f.str(d.message);
      if (k < 7) return WsjtxParse::Truncated;
      f.num(d.lowConfidence, r.boolean());
      f.num(d.offAir, r.boolean());
      return WsjtxParse::Ok;
    }
    case WSJTX_QSO_LOGGED: {
      WsjtxLogged &l = out.log;
      Fields f{r, l.fields};
      f.dt(l.timeOff);
      f.str(l.dxCall);
      if (l.fields < 2) return WsjtxParse::Truncated;
      f.str(l.dxGrid);
      f.num(l.txHz, r.u64());
      f.str(l.mode);
      f.str(l.rptSent);
      f.str(l.rptRcvd);
      f.str(l.txPower);
      f.str(l.comments);
      f.str(l.name);
      f.dt(l.timeOn);
      f.str(l.opCall);
      f.str(l.myCall);
      f.str(l.myGrid);
      f.str(l.exchSent);
      f.str(l.exchRcvd);
      f.str(l.propMode);
      return WsjtxParse::Ok;
    }
    default: return WsjtxParse::Ok;   // Clear, Close: the id is all
  }
}

// ---------------------------------------------------------------- message text
static void upperAscii(const char *in, char *out, size_t n) {
  size_t k = 0;
  for (; in && *in && k + 1 < n; in++) {
    unsigned char c = (unsigned char)*in;
    if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
    else if (c < 32 || c > 126) c = '?';
    out[k++] = (char)c;
  }
  if (n) out[k] = 0;
}

bool isGrid4(const char *t) {
  return t && strlen(t) == 4 && t[0] >= 'A' && t[0] <= 'R' && t[1] >= 'A' && t[1] <= 'R' && t[2] >= '0' && t[2] <= '9' &&
         t[3] >= '0' && t[3] <= '9' && strcmp(t, "RR73") != 0;
}

static bool isReport(const char *t) {   // -12, +03, R-07, R+10
  if (t[0] == 'R') t++;
  if (t[0] != '-' && t[0] != '+') return false;
  return t[1] >= '0' && t[1] <= '9' && t[2] >= '0' && t[2] <= '9' && t[3] == 0;
}

bool looksLikeCall(const char *t) {
  const size_t n = t ? strlen(t) : 0;
  if (n < 3 || n > 13) return false;
  bool digit = false, letter = false;
  for (size_t i = 0; i < n; i++) {
    const char c = t[i];
    if (c >= '0' && c <= '9') digit = true;
    else if (c >= 'A' && c <= 'Z') letter = true;
    else if (c != '/') return false;
  }
  if (!digit || !letter || t[0] == '/' || t[n - 1] == '/') return false;
  return !isGrid4(t) && !isReport(t) && strcmp(t, "RR73") != 0;
}

void baseCall(const char *call, char *out, size_t n) {
  if (!n) return;
  out[0] = 0;
  if (!call) return;
  // the longest '/' part that looks like a call; a call with no such part is kept whole
  const char *best = nullptr;
  size_t bestLen = 0;
  for (const char *p = call; *p;) {
    const char *e = strchr(p, '/');
    const size_t len = e ? (size_t)(e - p) : strlen(p);
    char part[16];
    if (len < sizeof part) {
      memcpy(part, p, len);
      part[len] = 0;
      if (looksLikeCall(part) && len > bestLen) {
        best = p;
        bestLen = len;
      }
    }
    if (!e) break;
    p = e + 1;
  }
  if (!best) {
    snprintf(out, n, "%s", call);
    return;
  }
  snprintf(out, n, "%.*s", (int)bestLen, best);
}

bool sameStation(const char *a, const char *b) {
  if (!a || !b || !*a || !*b) return false;
  if (!strcmp(a, b)) return true;
  char ba[16], bb[16];
  baseCall(a, ba, sizeof ba);
  baseCall(b, bb, sizeof bb);
  return *ba && !strcmp(ba, bb);
}

void dxccPart(const char *call, char *out, size_t n) {
  if (!n) return;
  char base[16];
  baseCall(call, base, sizeof base);
  const char *slash = call ? strchr(call, '/') : nullptr;
  // "PJ4/K1ABC": the part before the home call is the country; "K1ABC/P", "W2MXL/MM": the home call
  if (slash && strncmp(call, base, strlen(base)) != 0) snprintf(out, n, "%.*s", (int)(slash - call), call);
  else snprintf(out, n, "%s", base);
}

namespace {
struct Tokens {
  char t[10][16];
  int n = 0;
};
}   // namespace

// Splits on spaces; strips the <> of hashed calls; "<...>" (a hash WSJT-X could not resolve) becomes "".
static void tokenize(const char *s, Tokens &tk) {
  tk.n = 0;
  while (s && *s && tk.n < 10) {
    while (*s == ' ') s++;
    if (!*s) break;
    size_t len = 0;
    while (s[len] && s[len] != ' ') len++;
    char *dst = tk.t[tk.n++];
    size_t k = 0;
    for (size_t i = 0; i < len && k + 1 < sizeof tk.t[0]; i++)
      if (s[i] != '<' && s[i] != '>') dst[k++] = s[i];
    dst[k] = 0;
    if (!strcmp(dst, "...")) dst[0] = 0;
    s += len;
  }
}

static bool isCqWord(const char *t) { return !strcmp(t, "CQ") || !strcmp(t, "QRZ"); }

static bool isCqModifier(const char *t) {   // CQ DX, CQ POTA, CQ NA, CQ TEST, CQ 291 (WSJT-X: 1-4 letters or 3 digits)
  const size_t n = strlen(t);
  if (n == 3 && t[0] >= '0' && t[0] <= '9' && t[1] >= '0' && t[1] <= '9' && t[2] >= '0' && t[2] <= '9') return true;
  if (n < 1 || n > 4) return false;
  for (size_t i = 0; i < n; i++)
    if (t[i] < 'A' || t[i] > 'Z') return false;
  return true;
}

static void joinFrom(const Tokens &tk, int i, char *out, size_t n) {
  out[0] = 0;
  for (; i < tk.n; i++) {
    const size_t used = strlen(out);
    if (used + 1 >= n) break;
    snprintf(out + used, n - used, "%s%s", used ? " " : "", tk.t[i]);
  }
}

static void setGrid(FtMsg &m) {
  const char *g = m.extra;
  if (g[0] == 'R' && g[1] == ' ') g += 2;   // EU VHF "R FN20"
  if (isGrid4(g)) snprintf(m.grid, sizeof m.grid, "%s", g);
}

void parseFtMessage(const char *text, FtMsg &m) {
  m = FtMsg();
  char up[64];
  upperAscii(text, up, sizeof up);
  // DXpedition (fox) message: "K1ABC RR73; W9XYZ <KH1/KH7Z> -08"
  if (char *semi = strchr(up, ';')) {
    *semi = 0;
    Tokens a, b;
    tokenize(up, a);
    tokenize(semi + 1, b);
    if (a.n >= 1 && b.n >= 2 && looksLikeCall(a.t[0]) && looksLikeCall(b.t[0])) {
      m.kind = FtKind::Std;
      snprintf(m.to, sizeof m.to, "%s", a.t[0]);
      snprintf(m.to2, sizeof m.to2, "%s", b.t[0]);
      snprintf(m.from, sizeof m.from, "%s", b.t[1]);
      if (b.n >= 3) snprintf(m.extra, sizeof m.extra, "%s", b.t[2]);
      return;
    }
    *semi = ';';
  }
  Tokens tk;
  tokenize(up, tk);
  if (tk.n >= 2 && isCqWord(tk.t[0])) {
    int i = 1;
    if (tk.n >= 3 && isCqModifier(tk.t[1]) && !looksLikeCall(tk.t[1]) && (looksLikeCall(tk.t[2]) || !*tk.t[2])) {
      snprintf(m.cqMod, sizeof m.cqMod, "%s", tk.t[1]);
      i = 2;
    }
    if (looksLikeCall(tk.t[i]) || !*tk.t[i]) {
      m.kind = FtKind::Cq;
      snprintf(m.from, sizeof m.from, "%s", tk.t[i]);
      joinFrom(tk, i + 1, m.extra, sizeof m.extra);
      setGrid(m);
      return;
    }
  }
  // "TO FROM [extra]": either call may be an unresolved hash ("")
  if (tk.n >= 2 && (looksLikeCall(tk.t[0]) || !*tk.t[0]) && (looksLikeCall(tk.t[1]) || !*tk.t[1]) &&
      (*tk.t[0] || *tk.t[1])) {
    m.kind = FtKind::Std;
    snprintf(m.to, sizeof m.to, "%s", tk.t[0]);
    snprintf(m.from, sizeof m.from, "%s", tk.t[1]);
    joinFrom(tk, 2, m.extra, sizeof m.extra);
    setGrid(m);
    return;
  }
}

static bool startsWith(const char *s, const std::string &prefix) {
  return !prefix.empty() && !strncmp(s, prefix.c_str(), prefix.size());
}

DecodeClass classifyDecode(const char *text, const FtMsg &m, const Settings &s, bool *addressed) {
  if (addressed) *addressed = false;
  const char *mine[2] = {s.call.c_str(), s.highlightCall.c_str()};
  bool fromMe = false;
  for (const char *c : mine) fromMe |= sameStation(m.from, c);
  if (!fromMe) {   // his own signal heard by a second rig is not news
    bool to = false;
    for (const char *c : mine) to |= sameStation(m.to, c) || sameStation(m.to2, c);
    if (to) {
      if (addressed) *addressed = true;
      return DecodeClass::Me;
    }
    char up[64];
    upperAscii(text, up, sizeof up);
    Tokens tk;
    tokenize(up, tk);
    for (int i = 0; i < tk.n; i++)
      for (const char *c : mine)
        if (sameStation(tk.t[i], c)) return DecodeClass::Me;
  }
  if (*m.from && !fromMe) {
    for (const std::string &w : s.watchCalls)
      if (sameStation(m.from, w.c_str())) return DecodeClass::Watch;
    char pfx[16];
    dxccPart(m.from, pfx, sizeof pfx);
    for (const std::string &w : s.watchDxcc)
      if (startsWith(pfx, w)) return DecodeClass::Watch;
    for (const std::string &w : s.watchGrids)
      if (*m.grid && startsWith(m.grid, w)) return DecodeClass::Watch;
  }
  return m.kind == FtKind::Cq && !fromMe ? DecodeClass::Cq : DecodeClass::Other;
}

// ---------------------------------------------------------------- bands
const char *bandForHz(uint64_t hz) {
  static const struct {
    uint32_t lo, hi;
    const char *name;
  } BANDS[] = {{1800000, 2000000, "160M"},   {3500000, 4000000, "80M"},    {5060000, 5450000, "60M"},
               {7000000, 7300000, "40M"},    {10100000, 10150000, "30M"},  {14000000, 14350000, "20M"},
               {18068000, 18168000, "17M"},  {21000000, 21450000, "15M"},  {24890000, 24990000, "12M"},
               {28000000, 29700000, "10M"},  {50000000, 54000000, "6M"}};
  for (const auto &b : BANDS)
    if (hz >= b.lo && hz <= b.hi) return b.name;
  return "";
}

void formatMHz(uint64_t hz, char *out, size_t n) {
  const uint64_t khz = (hz + 500) / 1000;
  snprintf(out, n, "%llu.%03llu", (unsigned long long)(khz / 1000), (unsigned long long)(khz % 1000));
}

// ---------------------------------------------------------------- state
// Member by member: a WsjtxState temporary would put ~6 KB on the caller's stack (the ESP32 loop task has 8 KB).
void WsjtxState::reset() {
  for (WsjtxClient &c : clients) c = WsjtxClient();
  for (WsjtxDecodeRow &r : ring_) r = WsjtxDecodeRow();
  head_ = nDecodes_ = 0;
  lastDecodeMs_ = 0;
  anyDecode_ = false;
  txSessionMs_ = lastTxEndMs_ = 0;
  anyTx_ = false;
  for (Alerted &a : alerted_) a = Alerted();
  for (Heard &h : heard_) h = Heard();
  nextAlert_ = 0;
  callingSeq = callingMs = 0;
  callingCall[0] = 0;
  callingSnr = 0;
  loggedSeq = loggedCount = 0;
  logged = WsjtxLoggedQso();
  packets = bad = ignored = lastPacketMs = 0;
  lastError = WsjtxParse::Ok;
}

WsjtxClient *WsjtxState::client(const char *id, uint32_t nowMs, bool create) {
  for (WsjtxClient &c : clients)
    if (c.used && !strcmp(c.id, id)) return &c;
  if (!create) return nullptr;
  WsjtxClient *slot = nullptr;
  for (WsjtxClient &c : clients)
    if (!c.used) {
      slot = &c;
      break;
    }
  if (!slot) {   // full: replace the one heard longest ago
    slot = &clients[0];
    for (WsjtxClient &c : clients)
      if (nowMs - c.lastMs > nowMs - slot->lastMs) slot = &c;
  }
  *slot = WsjtxClient();
  slot->used = true;
  snprintf(slot->id, sizeof slot->id, "%s", id);
  slot->lastMs = nowMs;
  return slot;
}

WsjtxParse WsjtxState::packet(const uint8_t *p, size_t n, uint32_t nowMs, const Settings &s) {
  WsjtxMessage m;
  const WsjtxParse r = wsjtxParse(p, n, m);
  packets++;
  lastPacketMs = nowMs;
  if (r == WsjtxParse::Ok) apply(m, nowMs, s);
  else if (r == WsjtxParse::Ignored) ignored++;
  else {
    bad++;
    lastError = r;
  }
  return r;
}

void WsjtxState::apply(const WsjtxMessage &m, uint32_t nowMs, const Settings &s) {
  switch (m.type) {
    case WSJTX_HEARTBEAT: {
      WsjtxClient *c = client(m.id, nowMs, true);
      c->heard = true;
      c->lastMs = nowMs;
      break;
    }
    case WSJTX_STATUS: {
      WsjtxClient *c = client(m.id, nowMs, true);
      const bool wasTx = c->haveStatus && c->st.transmitting;
      c->st = m.st;
      c->haveStatus = c->heard = true;
      c->lastMs = c->statusMs = nowMs;
      snprintf(c->band, sizeof c->band, "%s", bandForHz(m.st.dialHz));
      if (!wasTx && m.st.transmitting) {
        c->txStartMs = nowMs;
        c->everTx = true;
        bool otherTx = false;
        for (const WsjtxClient &o : clients) otherTx |= &o != c && o.used && o.haveStatus && o.st.transmitting;
        if (!anyTx_ || (!otherTx && nowMs - lastTxEndMs_ > WSJTX_TX_SESSION_GAP_MS)) txSessionMs_ = nowMs;
        anyTx_ = true;
      } else if (wasTx && !m.st.transmitting) {
        c->txEndMs = lastTxEndMs_ = nowMs;
      }
      break;
    }
    case WSJTX_DECODE: {
      if (!m.dec.isNew) break;   // replayed (an old decode re-sent on a Replay request): already seen or stale
      WsjtxClient *c = client(m.id, nowMs, true);
      onDecode((int)(c - clients), m.dec, nowMs, s);
      break;
    }
    case WSJTX_CLEAR: {   // the Band Activity window was erased: drop that client's decodes
      WsjtxClient *c = client(m.id, nowMs, false);
      if (!c) break;
      const uint8_t idx = (uint8_t)(c - clients);
      // compact in place, oldest first (no 5 KB copy on the loop task's stack)
      const int oldest = (head_ - nDecodes_ + WSJTX_DECODES) % WSJTX_DECODES;
      int k = 0;
      for (int i = 0; i < nDecodes_; i++) {
        const int from = (oldest + i) % WSJTX_DECODES;
        if (ring_[from].client == idx) continue;
        const int to = (oldest + k++) % WSJTX_DECODES;
        if (to != from) ring_[to] = ring_[from];
      }
      nDecodes_ = k;
      head_ = (oldest + k) % WSJTX_DECODES;
      break;
    }
    case WSJTX_QSO_LOGGED: {
      logged = WsjtxLoggedQso();
      logged.ms = nowMs;
      upperAscii(m.log.dxCall, logged.call, sizeof logged.call);
      upperAscii(m.log.dxGrid, logged.grid, sizeof logged.grid);
      upperAscii(m.log.mode, logged.mode, sizeof logged.mode);
      logged.hz = m.log.txHz;
      logged.offEpoch = m.log.timeOff.epoch();
      snprintf(logged.band, sizeof logged.band, "%s", bandForHz(m.log.txHz));
      loggedSeq++;
      loggedCount++;
      break;
    }
    case WSJTX_CLOSE: {
      WsjtxClient *c = client(m.id, nowMs, false);
      if (!c) break;
      if (c->haveStatus && c->st.transmitting) lastTxEndMs_ = nowMs;
      *c = WsjtxClient();
      break;
    }
    default: break;
  }
}

void WsjtxState::onDecode(int ci, const WsjtxDecode &d, uint32_t nowMs, const Settings &s) {
  const WsjtxClient &c = clients[ci];
  WsjtxDecodeRow r;
  r.ms = nowMs;
  r.snr = (int16_t)(d.snr < -99 ? -99 : d.snr > 99 ? 99 : d.snr);
  r.timeMs = d.timeMs;
  r.client = (uint8_t)ci;
  snprintf(r.band, sizeof r.band, "%s", c.band);
  upperAscii(d.mode, r.mode, sizeof r.mode);
  upperAscii(d.message, r.text, sizeof r.text);
  parseFtMessage(r.text, r.msg);
  bool addressed = false;
  r.cls = classifyDecode(r.text, r.msg, s, &addressed);
  r.lowConfidence = d.lowConfidence;
  addDecodeRow(r);
  if (!d.lowConfidence && !d.offAir && *r.msg.from && !sameStation(r.msg.from, s.call.c_str()))
    noteHeard(r.msg.from, r.msg.grid, r.band, nowMs, s);
  // CALLING YOU: a decode addressed to him, from a station he is not already working (WSJT-X's DX call), not a
  // doubtful or played-back decode, not the same station again within 2 minutes, and not while he is operating (any
  // WSJT-X transmitting now or within the last 3 minutes; the decode list in WSJT-X shows the caller).
  if (!addressed || d.lowConfidence || d.offAir || !*r.msg.from || sameStation(r.msg.from, c.st.dxCall)) return;
  if (transmittedWithin(nowMs, WSJTX_CALLING_QUIET_MS)) return;
  for (const Alerted &a : alerted_)
    if (a.call[0] && nowMs - a.ms < WSJTX_REALERT_MS && sameStation(a.call, r.msg.from)) return;
  Alerted &a = alerted_[nextAlert_];
  nextAlert_ = (nextAlert_ + 1) % 4;
  snprintf(a.call, sizeof a.call, "%s", r.msg.from);
  a.ms = nowMs;
  callingSeq++;
  callingMs = nowMs;
  snprintf(callingCall, sizeof callingCall, "%s", r.msg.from);
  callingSnr = r.snr;
}

void WsjtxState::noteHeard(const char *call, const char *grid, const char *band, uint32_t nowMs, const Settings &s) {
  char base[16];
  baseCall(call, base, sizeof base);
  uint32_t key = 2166136261u;
  for (const char *p = base; *p; p++) key = (key ^ (uint8_t)*p) * 16777619u;
  uint16_t km = WSJTX_HEARD_NO_KM;
  double la, lo;
  if (grid && *grid && s.haveLocation && gridToLatLon(grid, la, lo)) {
    const double d = greatCircleKm(s.lat, s.lon, la, lo);
    km = (uint16_t)(d < 0 ? 0 : d > 20100 ? 20100 : d + 0.5);
  }
  Heard *slot = nullptr;
  for (Heard &h : heard_) {
    if (h.used && h.key == key && !strcmp(h.band, band)) {
      slot = &h;
      break;
    }
    if (!slot || (slot->used && (!h.used || nowMs - h.ms > nowMs - slot->ms))) slot = &h;   // free, else oldest
  }
  if (!slot->used || slot->key != key || strcmp(slot->band, band)) {
    *slot = Heard();
    slot->used = true;
    slot->key = key;
    slot->km = WSJTX_HEARD_NO_KM;
    snprintf(slot->band, sizeof slot->band, "%s", band);
  }
  slot->ms = nowMs;
  if (km != WSJTX_HEARD_NO_KM) slot->km = km;
}

WsjtxHeardSummary WsjtxState::heard(uint32_t nowMs) const {
  WsjtxHeardSummary r;
  const WsjtxClient *c = current(nowMs);
  if (c && c->band[0]) snprintf(r.band, sizeof r.band, "%s", c->band);
  else {
    const Heard *newest = nullptr;
    for (const Heard &h : heard_)
      if (h.used && nowMs - h.ms < WSJTX_HEARD_MS && (!newest || nowMs - h.ms < nowMs - newest->ms)) newest = &h;
    if (!newest) return r;
    snprintf(r.band, sizeof r.band, "%s", newest->band);
  }
  for (const Heard &h : heard_) {
    if (!h.used || nowMs - h.ms >= WSJTX_HEARD_MS || strcmp(h.band, r.band)) continue;
    r.count++;
    if (h.km != WSJTX_HEARD_NO_KM && h.km > r.km) r.km = h.km;
  }
  return r;
}

void WsjtxState::addDecodeRow(const WsjtxDecodeRow &r) {
  ring_[head_] = r;
  head_ = (head_ + 1) % WSJTX_DECODES;
  if (nDecodes_ < WSJTX_DECODES) nDecodes_++;
  lastDecodeMs_ = r.ms;
  anyDecode_ = true;
}

const WsjtxDecodeRow &WsjtxState::decode(int i) const {
  const int oldest = (head_ - nDecodes_ + WSJTX_DECODES) % WSJTX_DECODES;
  return ring_[(oldest + (i < 0 ? 0 : i)) % WSJTX_DECODES];
}

bool WsjtxState::active(uint32_t nowMs) const {
  for (const WsjtxClient &c : clients)
    if (c.used && c.heard && nowMs - c.lastMs < WSJTX_ACTIVE_MS) return true;
  return false;
}

// Transmitting, or Enable TX on and transmitted in the last WSJTX_ONAIR_HOLD_MS (WsjtxState::onAir).
static bool clientOnAir(const WsjtxClient &c, uint32_t nowMs) {
  if (!c.haveStatus) return false;
  if (c.st.transmitting) return true;
  return c.st.txEnabled && c.everTx && nowMs - c.txEndMs < WSJTX_ONAIR_HOLD_MS;
}

const WsjtxClient *WsjtxState::current(uint32_t nowMs) const {
  const WsjtxClient *best = nullptr;
  bool bestOn = false;
  for (const WsjtxClient &c : clients) {
    if (!c.used || !c.heard || nowMs - c.lastMs >= WSJTX_ACTIVE_MS) continue;
    if (c.haveStatus && c.st.transmitting) return &c;
    const bool on = clientOnAir(c, nowMs);
    if (!best || (on && !bestOn) ||
        (on == bestOn && ((c.haveStatus && !best->haveStatus) ||
                          (c.haveStatus == best->haveStatus && nowMs - c.lastMs < nowMs - best->lastMs)))) {
      best = &c;
      bestOn = on;
    }
  }
  return best;
}

bool WsjtxState::transmittedWithin(uint32_t nowMs, uint32_t ms) const {
  for (const WsjtxClient &o : clients)   // a client that went silent mid-transmit counts as stopped at its last packet
    if (o.used && o.haveStatus && o.st.transmitting && nowMs - o.lastMs < ms) return true;
  return anyTx_ && nowMs - lastTxEndMs_ < ms;
}

bool WsjtxState::transmitting(uint32_t nowMs) const {
  const WsjtxClient *c = current(nowMs);
  return c && c->haveStatus && c->st.transmitting;
}

bool WsjtxState::onAir(uint32_t nowMs) const {
  const WsjtxClient *c = current(nowMs);
  return c && clientOnAir(*c, nowMs);
}

int64_t WsjtxState::lastDecodeAgeMs(uint32_t nowMs) const { return anyDecode_ ? (int64_t)(nowMs - lastDecodeMs_) : -1; }

std::string wsjtxStatusJson(const Settings &s, const WsjtxState &w, uint32_t nowMs, const std::string &listen) {
  JsonDocument d(jsonAllocator());
  d["enabled"] = s.wsjtxEnabled;
  d["listen"] = listen;
  const bool act = w.active(nowMs);
  d["active"] = act;
  const WsjtxClient *c = w.current(nowMs);
  d["client"] = c ? c->id : "";
  d["mode"] = c && c->haveStatus ? c->st.mode : "";
  d["band"] = c && c->haveStatus ? c->band : "";
  d["dialHz"] = c && c->haveStatus ? c->st.dialHz : 0;
  d["transmitting"] = w.transmitting(nowMs);
  d["txEnabled"] = c && c->haveStatus && c->st.txEnabled;
  d["onAir"] = w.onAir(nowMs);
  const int64_t age = w.lastDecodeAgeMs(nowMs);
  if (age >= 0) d["lastDecodeAgeS"] = age / 1000;
  else d["lastDecodeAgeS"] = nullptr;
  int n = 0;
  for (const WsjtxClient &k : w.clients) n += k.used && k.heard && nowMs - k.lastMs < WSJTX_ACTIVE_MS;
  d["clients"] = n;
  d["decodes"] = w.decodeCount();
  d["packets"] = w.packets;
  d["bad"] = w.bad;
  d["lastError"] = w.bad ? wsjtxParseName(w.lastError) : "";
  if (w.packets) d["lastPacketAgeS"] = (nowMs - w.lastPacketMs) / 1000;
  else d["lastPacketAgeS"] = nullptr;
  d["logged"] = w.loggedCount;
  std::string out;
  serializeJson(d, out);
  return out;
}
