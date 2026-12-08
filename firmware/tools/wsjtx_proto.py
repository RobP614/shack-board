"""WSJT-X UDP message encoder / decoder (stdlib only), shared by wsjtx_fake.py, wsjtx_capture.py and
gen_wsjtx_captures.py.

Written from WSJT-X Network/NetworkMessage.hpp (https://git.code.sf.net/p/wsjt/wsjtx, master
b4f9a431bcf6449df8f37b56de79d48b665b044c, 2025-02-04, WSJT-X 2.7.0), independently of the firmware's C++ parser
(src/core/wsjtx.cpp), so the two check each other. Qt QDataStream, big endian:
  header  quint32 magic 0xADBCCBDA, quint32 schema (3), quint32 type, utf8 id
  utf8    quint32 length + bytes, 0xFFFFFFFF = null
  bool    1 byte;  float fields go out as IEEE double;  QTime = quint32 ms since midnight
  QDateTime = qint64 Julian day, quint32 ms since midnight, quint8 timespec (1 = UTC)
"""
import datetime as _dt
import struct

MAGIC = 0xADBCCBDA
SCHEMA = 3
HEARTBEAT, STATUS, DECODE, CLEAR, REPLY, QSO_LOGGED, CLOSE = 0, 1, 2, 3, 4, 5, 6
TYPE_NAMES = {0: "Heartbeat", 1: "Status", 2: "Decode", 3: "Clear", 4: "Reply", 5: "QSOLogged", 6: "Close",
              7: "Replay", 8: "HaltTx", 9: "FreeText", 10: "WSPRDecode", 11: "Location", 12: "LoggedADIF",
              13: "HighlightCallsign", 14: "SwitchConfiguration", 15: "Configure"}


# ---------------------------------------------------------------- encoding
def u8(v): return struct.pack(">B", v)
def boolean(v): return struct.pack(">B", 1 if v else 0)
def u32(v): return struct.pack(">I", v & 0xFFFFFFFF)
def i32(v): return struct.pack(">i", v)
def u64(v): return struct.pack(">Q", v)
def i64(v): return struct.pack(">q", v)
def f64(v): return struct.pack(">d", v)


def utf8(s):
    if s is None:
        return u32(0xFFFFFFFF)
    b = s.encode("utf-8")
    return u32(len(b)) + b


def qtime(t):
    """datetime.time or ms since midnight."""
    if isinstance(t, int):
        return u32(t)
    return u32(((t.hour * 60 + t.minute) * 60 + t.second) * 1000 + t.microsecond // 1000)


def qdatetime(d):
    """UTC datetime -> QDateTime (Qt_5_4): Julian day, ms since midnight, timespec 1 (UTC)."""
    jd = d.date().toordinal() + 1721425   # proleptic Gregorian ordinal -> Julian day number
    return i64(jd) + qtime(d.time()) + u8(1)


def header(type_, id_, schema=SCHEMA):
    return u32(MAGIC) + u32(schema) + u32(type_) + utf8(id_)


def heartbeat(id_="WSJT-X", max_schema=3, version="2.7.0", revision="b4f9a4"):
    return header(HEARTBEAT, id_) + u32(max_schema) + utf8(version) + utf8(revision)


def status(id_="WSJT-X", dial=14074000, mode="FT8", dx_call="", report="-10", tx_mode="FT8", tx_enabled=False,
           transmitting=False, decoding=False, rx_df=1500, tx_df=1500, de_call="W2MXL", de_grid="FN20",
           dx_grid="", tx_watchdog=False, sub_mode="", fast_mode=False, special_op=0, freq_tolerance=0xFFFFFFFF,
           tr_period=15, config_name="Default", tx_message="", fields=None):
    """Every Status field up to Tx Message. fields=N keeps only the first N fields after the id (older WSJT-X)."""
    parts = [u64(dial), utf8(mode), utf8(dx_call), utf8(report), utf8(tx_mode), boolean(tx_enabled),
             boolean(transmitting), boolean(decoding), u32(rx_df), u32(tx_df), utf8(de_call), utf8(de_grid),
             utf8(dx_grid), boolean(tx_watchdog), utf8(sub_mode), boolean(fast_mode), u8(special_op),
             u32(freq_tolerance), u32(tr_period), utf8(config_name), utf8(tx_message)]
    if fields is not None:
        parts = parts[:fields]
    return header(STATUS, id_) + b"".join(parts)


def decode(message, id_="WSJT-X", new=True, time=None, snr=-10, dt=0.2, df=1234, mode="~", low_confidence=False,
           off_air=False):
    """mode is WSJT-X's one-character code: '~' FT8, '+' FT4, '#' JT65, '@' JT9, ':' Q65 ..."""
    if time is None:
        time = _dt.datetime.now(_dt.timezone.utc).time()
    return (header(DECODE, id_) + boolean(new) + qtime(time) + i32(snr) + f64(dt) + u32(df) + utf8(mode) +
            utf8(message) + boolean(low_confidence) + boolean(off_air))


def clear(id_="WSJT-X"):
    return header(CLEAR, id_)


def qso_logged(dx_call, dx_grid="", tx_hz=14075500, mode="FT8", rpt_sent="-10", rpt_rcvd="-12", tx_power="100",
               comments="", name="", time_off=None, time_on=None, id_="WSJT-X", op_call="", my_call="W2MXL",
               my_grid="FN20", exch_sent="", exch_rcvd="", prop_mode=""):
    now = _dt.datetime.now(_dt.timezone.utc).replace(tzinfo=None)
    time_off = time_off or now
    time_on = time_on or (time_off - _dt.timedelta(minutes=2))
    return (header(QSO_LOGGED, id_) + qdatetime(time_off) + utf8(dx_call) + utf8(dx_grid) + u64(tx_hz) + utf8(mode) +
            utf8(rpt_sent) + utf8(rpt_rcvd) + utf8(tx_power) + utf8(comments) + utf8(name) + qdatetime(time_on) +
            utf8(op_call) + utf8(my_call) + utf8(my_grid) + utf8(exch_sent) + utf8(exch_rcvd) + utf8(prop_mode))


def close(id_="WSJT-X"):
    return header(CLOSE, id_)


# ---------------------------------------------------------------- decoding (for wsjtx_capture.py --show)
class Reader:
    def __init__(self, b):
        self.b, self.i = b, 0

    def take(self, n):
        if self.i + n > len(self.b):
            raise EOFError
        v = self.b[self.i:self.i + n]
        self.i += n
        return v

    def u8(self): return self.take(1)[0]
    def boolean(self): return self.u8() != 0
    def u32(self): return struct.unpack(">I", self.take(4))[0]
    def i32(self): return struct.unpack(">i", self.take(4))[0]
    def u64(self): return struct.unpack(">Q", self.take(8))[0]
    def i64(self): return struct.unpack(">q", self.take(8))[0]
    def f64(self): return struct.unpack(">d", self.take(8))[0]

    def utf8(self):
        n = self.u32()
        return None if n == 0xFFFFFFFF else self.take(n).decode("utf-8", "replace")

    def qdatetime(self):
        jd, ms, spec = self.i64(), self.u32(), self.u8()
        off = self.i32() if spec == 2 else 0
        try:
            d = _dt.datetime.fromordinal(jd - 1721425) + _dt.timedelta(milliseconds=ms)
            return d.isoformat() + ("Z" if spec == 1 else f"{off:+d}s" if spec == 2 else "")
        except (ValueError, OverflowError):
            return f"jd={jd} ms={ms} spec={spec}"


FIELDS = {
    HEARTBEAT: [("maxSchema", "u32"), ("version", "utf8"), ("revision", "utf8")],
    STATUS: [("dialHz", "u64"), ("mode", "utf8"), ("dxCall", "utf8"), ("report", "utf8"), ("txMode", "utf8"),
             ("txEnabled", "boolean"), ("transmitting", "boolean"), ("decoding", "boolean"), ("rxDf", "u32"),
             ("txDf", "u32"), ("deCall", "utf8"), ("deGrid", "utf8"), ("dxGrid", "utf8"), ("txWatchdog", "boolean"),
             ("subMode", "utf8"), ("fastMode", "boolean"), ("specialOp", "u8"), ("freqTolerance", "u32"),
             ("trPeriod", "u32"), ("configName", "utf8"), ("txMessage", "utf8")],
    DECODE: [("new", "boolean"), ("timeMs", "u32"), ("snr", "i32"), ("dt", "f64"), ("df", "u32"), ("mode", "utf8"),
             ("message", "utf8"), ("lowConfidence", "boolean"), ("offAir", "boolean")],
    QSO_LOGGED: [("timeOff", "qdatetime"), ("dxCall", "utf8"), ("dxGrid", "utf8"), ("txHz", "u64"), ("mode", "utf8"),
                 ("rptSent", "utf8"), ("rptRcvd", "utf8"), ("txPower", "utf8"), ("comments", "utf8"),
                 ("name", "utf8"), ("timeOn", "qdatetime"), ("opCall", "utf8"), ("myCall", "utf8"),
                 ("myGrid", "utf8"), ("exchSent", "utf8"), ("exchRcvd", "utf8"), ("propMode", "utf8")],
}


def parse(b):
    """dict with magic/schema/type/id and the known fields that were present (older versions send fewer)."""
    r = Reader(b)
    out = {}
    try:
        magic = r.u32()
        out["magic_ok"] = magic == MAGIC
        if magic != MAGIC:
            return out
        out["schema"], t = r.u32(), r.u32()
        out["type"] = TYPE_NAMES.get(t, str(t))
        out["id"] = r.utf8()
        for name, kind in FIELDS.get(t, []):
            out[name] = getattr(r, kind)()
    except EOFError:
        out["truncated"] = True
    if r.i < len(b):
        out["extra_bytes"] = len(b) - r.i
    return out
