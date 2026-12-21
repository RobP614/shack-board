#pragma once
// WSJT-X UDP messages (SPEC section 4, ARCHITECTURE section 9). Portable: the HAL (AsyncUDP on the board, a POSIX
// socket in the simulator) copies each datagram into a queue; the loop task hands it to WsjtxState::packet(), which
// parses it here. Nothing in this file allocates, and no read ever goes past the datagram.
//
// Protocol source: WSJT-X Network/NetworkMessage.hpp, official repository https://git.code.sf.net/p/wsjt/wsjtx,
// master at commit b4f9a431bcf6449df8f37b56de79d48b665b044c (2025-02-04, WSJT-X 2.7.0), fetched 2026-12-08.
// Its comments define every message and field:
//   header   quint32 magic 0xADBCCBDA, quint32 schema (2 = Qt_5_2, 3 = Qt_5_4; 1 = Qt_5_0 is broken), quint32 type,
//            utf8 id (the client's unique key, e.g. "WSJT-X" or "WSJT-X - FT991A" with --rig-name)
//   types    big endian (QDataStream). utf8 = quint32 length + bytes, 0xFFFFFFFF = null (empty is length 0).
//            bool = 1 byte. float fields are serialised as IEEE double. QTime = quint32 ms since midnight.
//            QDateTime = qint64 Julian day, quint32 ms, quint8 timespec (0 local, 1 UTC, 2 offset + qint32 s,
//            3 time zone + a QTimeZone, which WSJT-X avoids).
//   rules    unknown message types are ignored; fields may be appended to a message at any time, so extra bytes
//            after the known fields are ignored, and older WSJT-X versions send fewer (missing trailing fields keep
//            their defaults here). Heartbeats every 15 s (NetworkMessage::pulse).
// Parsed: 0 Heartbeat, 1 Status (every field up to Tx Message), 2 Decode, 3 Clear, 5 QSO Logged, 6 Close. Others
// (4 Reply, 7 Replay, 8 Halt Tx, 9 Free Text, 10 WSPR Decode, 11 Location, 12 Logged ADIF, 13 Highlight Callsign,
// 14 Switch Configuration, 15 Configure, ...) are counted and ignored.
#include <stddef.h>
#include <stdint.h>

#include <string>

struct Settings;

constexpr uint32_t WSJTX_MAGIC = 0xADBCCBDA;
constexpr size_t WSJTX_MAX_PACKET = 1024;            // bigger datagrams are dropped before they are queued
constexpr uint32_t WSJTX_ACTIVE_MS = 30000;           // "active" = a Status or Heartbeat in the last 30 s
constexpr uint32_t WSJTX_DECODE_FRESH_MS = 90000;     // decodes older than this are not shown (6 FT8 periods)
constexpr uint32_t WSJTX_TX_SESSION_GAP_MS = 60000;   // a transmit after this long without one starts a new session
constexpr uint32_t WSJTX_ONAIR_HOLD_MS = 35000;       // ON AIR holds through receive slots while Enable TX is on and
                                                      // the last transmit ended less than this ago (one FT8 RX slot
                                                      // plus a skipped one; 2026-12-08 owner decision)
constexpr uint32_t WSJTX_REALERT_MS = 120000;         // the same station calling again within this: no new alert
constexpr uint32_t WSJTX_CALLING_QUIET_MS = 180000;   // no CALLING YOU while any WSJT-X is transmitting or one
                                                      // transmitted less than this ago: he is at the radio and sees
                                                      // the caller there (2026-12-20 owner decision)
constexpr int WSJTX_DECODES = 40;                     // decode ring buffer
constexpr int WSJTX_HEARD = 256;                      // stations heard (the "My station today" screen)
constexpr uint32_t WSJTX_HEARD_MS = 15UL * 60 * 1000;   // ... counted over the last 15 minutes
constexpr uint16_t WSJTX_HEARD_NO_KM = 0xFFFF;
constexpr int WSJTX_CLIENTS = 4;                      // WSJT-X instances tracked at once (one per rig)

enum WsjtxType : uint32_t {
  WSJTX_HEARTBEAT = 0,
  WSJTX_STATUS = 1,
  WSJTX_DECODE = 2,
  WSJTX_CLEAR = 3,
  WSJTX_QSO_LOGGED = 5,
  WSJTX_CLOSE = 6,
};

// Bounded QDataStream reader. Every read checks the bytes left; a short read sets ok() false, returns 0 / "" and
// every later read fails too. Never reads past the end.
class QdsReader {
 public:
  QdsReader(const uint8_t *p, size_t n) : p_(p), n_(n) {}
  bool ok() const { return ok_; }
  size_t remaining() const { return ok_ ? n_ - pos_ : 0; }
  uint8_t u8();
  bool boolean() { return u8() != 0; }
  uint32_t u32();
  int32_t i32() { return (int32_t)u32(); }
  uint64_t u64();
  int64_t i64() { return (int64_t)u64(); }
  double f64();
  // utf8 / QByteArray. Copies at most cap - 1 bytes (cut at a UTF-8 character boundary) and skips the rest; null
  // (0xFFFFFFFF) reads as "" with *isNull = true. A length past the end of the datagram fails (ok() false).
  bool utf8(char *out, size_t cap, bool *isNull = nullptr);
  bool skip(size_t n);
  // QString (UTF-16 with a byte length), only inside a QTimeZone: skipped, or compared with an ASCII string.
  bool qstringEquals(const char *ascii);

 private:
  bool need(size_t n);
  const uint8_t *p_;
  size_t n_, pos_ = 0;
  bool ok_ = true;
};

struct QDateTimeV {
  bool valid = false;
  int64_t julianDay = 0;
  uint32_t ms = 0xFFFFFFFF;   // ms since midnight, 0xFFFFFFFF = invalid time
  uint8_t spec = 0;           // 0 local, 1 UTC, 2 offset, 3 time zone
  int32_t offsetS = 0;
  int64_t epoch() const;      // UTC epoch s (local time treated as UTC), 0 if invalid
};
bool readQDateTime(QdsReader &r, QDateTimeV &out);

struct WsjtxHeartbeat {
  uint32_t maxSchema = 2;   // field added with schema 3: absent = 2
  char version[16] = "", revision[16] = "";
};

struct WsjtxStatus {
  uint64_t dialHz = 0;
  char mode[12] = "", dxCall[16] = "", report[8] = "", txMode[12] = "";
  bool txEnabled = false, transmitting = false, decoding = false;
  uint32_t rxDf = 0, txDf = 0;
  char deCall[16] = "", deGrid[8] = "", dxGrid[8] = "";
  bool txWatchdog = false;
  char subMode[4] = "";
  bool fastMode = false;
  uint8_t specialOp = 0;
  uint32_t freqTolerance = 0xFFFFFFFF, trPeriod = 0xFFFFFFFF;   // max = not applicable
  char configName[24] = "", txMessage[40] = "";
  int fields = 0;   // fields present after the id (older WSJT-X sends fewer; 21 = all up to Tx Message)
};

struct WsjtxDecode {
  bool isNew = false;
  uint32_t timeMs = 0;
  int32_t snr = 0;
  double dt = 0;
  uint32_t df = 0;
  char mode[8] = "", message[48] = "";
  bool lowConfidence = false, offAir = false;
};

struct WsjtxLogged {
  QDateTimeV timeOff, timeOn;
  char dxCall[16] = "", dxGrid[8] = "";
  uint64_t txHz = 0;
  char mode[12] = "", rptSent[8] = "", rptRcvd[8] = "", txPower[12] = "", comments[24] = "", name[24] = "";
  char opCall[16] = "", myCall[16] = "", myGrid[8] = "", exchSent[16] = "", exchRcvd[16] = "", propMode[8] = "";
  int fields = 0;
};

struct WsjtxMessage {
  uint32_t schema = 0, type = 0;
  char id[32] = "";
  WsjtxHeartbeat hb;
  WsjtxStatus st;
  WsjtxDecode dec;
  WsjtxLogged log;
};

enum class WsjtxParse : uint8_t {
  Ok,
  Ignored,      // a valid header with a message type this board does not use
  Short,        // not even a header
  BadMagic,
  BadSchema,    // schema other than 2 or 3
  Truncated,    // a field the message cannot do without is missing or runs past the end
};
const char *wsjtxParseName(WsjtxParse p);
WsjtxParse wsjtxParse(const uint8_t *p, size_t n, WsjtxMessage &out);

// ---- FT8 / FT4 message text ----
enum class FtKind : uint8_t { Free, Cq, Std };
struct FtMsg {
  FtKind kind = FtKind::Free;
  char to[14] = "", to2[14] = "", from[14] = "";   // to2: the second station of a DXpedition (fox) message
  char extra[12] = "";   // grid, report, R-07, RR73, 73, RRR, "R FN20", contest exchange ...
  char cqMod[6] = "";    // CQ DX / POTA / NA / 291 ...
  char grid[5] = "";     // the 4-character grid square given ("FN20" or "R FN20"), "" if none
};
// "CQ JA1XYZ PM95", "CQ DX EA8AB IL18", "W2MXL K9ABC -12", "<PJ4/K1ABC> W9XYZ RR73", "K1ABC RR73; W9XYZ <KH1/KH7Z> -08".
void parseFtMessage(const char *text, FtMsg &out);
bool looksLikeCall(const char *t);
bool isGrid4(const char *t);
// The home call of a compound call: "PJ4/K1ABC" -> "K1ABC", "W2MXL/P" -> "W2MXL".
void baseCall(const char *call, char *out, size_t n);
// Same station: equal, or the same home call ("W2MXL/P" matches "W2MXL"). Empty never matches.
bool sameStation(const char *a, const char *b);
// The prefix a DXCC watch entry is compared with: the first part of "PJ4/K1ABC", else the whole call.
void dxccPart(const char *call, char *out, size_t n);

enum class DecodeClass : uint8_t { Other, Cq, Watch, Me };
// Me: the message is to (or mentions) station.call or wsjtx.highlightCall. Watch: the sending station is in
// watchCalls, its call starts with a watchDxcc prefix, or the grid it gives starts with a watchGrids entry. Cq: a CQ
// or QRZ. `addressed` = to / to2 is one of his calls (what raises CALLING YOU).
DecodeClass classifyDecode(const char *text, const FtMsg &m, const Settings &s, bool *addressed = nullptr);

// ---- bands ----
const char *bandForHz(uint64_t hz);   // "160M" ... "6M" (SPEC section 3 bands), "" outside them
void formatMHz(uint64_t hz, char *out, size_t n);   // "14.074"

// ---- state ----
struct WsjtxClient {
  bool used = false;
  char id[32] = "";
  bool heard = false;           // a Status or Heartbeat has arrived (decodes alone do not make a client active)
  uint32_t lastMs = 0;          // last Status or Heartbeat
  bool haveStatus = false;
  uint32_t statusMs = 0;
  WsjtxStatus st;
  char band[6] = "";
  uint32_t txStartMs = 0, txEndMs = 0;
  bool everTx = false;
};

struct WsjtxDecodeRow {
  uint32_t ms = 0;              // when it arrived
  int16_t snr = 0;
  uint32_t timeMs = 0;          // WSJT-X decode time, ms since midnight UTC
  uint8_t client = 0;
  char band[6] = "";
  char mode[8] = "";
  char text[40] = "";           // upper case, printable ASCII
  FtMsg msg;
  DecodeClass cls = DecodeClass::Other;
  bool lowConfidence = false;
};

struct WsjtxLoggedQso {
  uint32_t ms = 0;
  char call[16] = "", grid[8] = "", band[6] = "", mode[12] = "";
  uint64_t hz = 0;
  int64_t offEpoch = 0;   // time off (UTC epoch s) from the message, 0 = not sent; the logbook dedupes on it
};

// Stations heard in the last WSJTX_HEARD_MS on one band (the "My station today" screen, page 2). Runtime only.
struct WsjtxHeardSummary {
  int count = 0;         // distinct stations (by home call)
  int km = -1;           // the farthest of them that gave a grid square, -1 = none (or no station location)
  char band[6] = "";     // the band counted: the current WSJT-X's, else the most recently heard
};

class WsjtxState {
 public:
  // Parses one datagram and applies it. Returns the parse result (counted in the stats either way).
  WsjtxParse packet(const uint8_t *p, size_t n, uint32_t nowMs, const Settings &s);
  void apply(const WsjtxMessage &m, uint32_t nowMs, const Settings &s);
  void reset();

  bool active(uint32_t nowMs) const;           // any client heard in the last 30 s
  // The client the screens follow: the one transmitting, else one on the air (onAir below) between transmissions,
  // else the most recent Status. nullptr = none active.
  const WsjtxClient *current(uint32_t nowMs) const;
  bool transmitting(uint32_t nowMs) const;
  // Any client transmitting now, or one stopped transmitting less than `ms` ago (blocks CALLING YOU).
  bool transmittedWithin(uint32_t nowMs, uint32_t ms) const;
  // In a QSO (what holds ON AIR): the current client is transmitting (even with Enable TX off, e.g. Tune), or it has
  // Enable TX on and its last transmission ended less than WSJTX_ONAIR_HOLD_MS ago (receiving between its slots).
  bool onAir(uint32_t nowMs) const;
  // Start of the transmit session the current transmission belongs to (ON AIR pulses for its first 10 s).
  uint32_t txSessionMs() const { return txSessionMs_; }
  int64_t lastDecodeAgeMs(uint32_t nowMs) const;   // -1 = none yet

  int decodeCount() const { return nDecodes_; }
  const WsjtxDecodeRow &decode(int i) const;   // 0 = oldest
  void addDecodeRow(const WsjtxDecodeRow &r);  // demo fixtures and tests
  void clearDecodes() { head_ = nDecodes_ = 0; }

  // A station sent a message (every confident, live decode with a sender, not his own call). `grid` "" = none;
  // the distance is from the station location (Settings::haveLocation). Public for demo mode and the tests.
  void noteHeard(const char *call, const char *grid, const char *band, uint32_t nowMs, const Settings &s);
  WsjtxHeardSummary heard(uint32_t nowMs) const;

  // Events for the alert screens. Sequence numbers start at 0 = never.
  uint32_t callingSeq = 0, callingMs = 0;
  char callingCall[16] = "";
  int16_t callingSnr = 0;
  uint32_t loggedSeq = 0, loggedCount = 0;   // loggedCount: QSOs logged since boot (Phase 4 logbook bump)
  WsjtxLoggedQso logged;

  // Stats for /api/status and the serial status line.
  uint32_t packets = 0, bad = 0, ignored = 0;
  uint32_t lastPacketMs = 0;
  WsjtxParse lastError = WsjtxParse::Ok;
  WsjtxClient clients[WSJTX_CLIENTS];

 private:
  WsjtxClient *client(const char *id, uint32_t nowMs, bool create);
  void onDecode(int client, const WsjtxDecode &d, uint32_t nowMs, const Settings &s);
  WsjtxDecodeRow ring_[WSJTX_DECODES];
  int head_ = 0, nDecodes_ = 0;
  uint32_t lastDecodeMs_ = 0;
  bool anyDecode_ = false;
  uint32_t txSessionMs_ = 0, lastTxEndMs_ = 0;
  bool anyTx_ = false;
  struct Alerted {
    char call[14];
    uint32_t ms;
  } alerted_[4] = {};
  struct Heard {
    bool used;
    uint32_t key, ms;   // key: FNV-1a of the home call
    uint16_t km;
    char band[6];
  } heard_[WSJTX_HEARD] = {};
  int nextAlert_ = 0;
};

// /api/status "wsjtx": {enabled, active, mode, band, dialHz, transmitting, txEnabled, onAir, lastDecodeAgeS, clients, packets, bad,
// lastError, decodes}. `listen` = what the platform is listening on ("224.0.0.1:2237", "" = not listening).
std::string wsjtxStatusJson(const Settings &s, const WsjtxState &w, uint32_t nowMs, const std::string &listen);
