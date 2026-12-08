#pragma once
// WSJT-X datagram builder for the native tests (big endian, Qt QDataStream), written from NetworkMessage.hpp.
#include <stdint.h>
#include <string.h>

#include <vector>

#include "core/wsjtx.h"

struct Buf {
  std::vector<uint8_t> b;
  Buf &u8(uint8_t v) {
    b.push_back(v);
    return *this;
  }
  Buf &boolean(bool v) { return u8(v ? 1 : 0); }
  Buf &u32(uint32_t v) {
    for (int i = 3; i >= 0; i--) b.push_back((uint8_t)(v >> (8 * i)));
    return *this;
  }
  Buf &i32(int32_t v) { return u32((uint32_t)v); }
  Buf &u64(uint64_t v) {
    u32((uint32_t)(v >> 32));
    return u32((uint32_t)v);
  }
  Buf &i64(int64_t v) { return u64((uint64_t)v); }
  Buf &f64(double d) {
    uint64_t bits;
    memcpy(&bits, &d, 8);
    return u64(bits);
  }
  Buf &str(const char *s) {
    if (!s) return u32(0xFFFFFFFFu);
    u32((uint32_t)strlen(s));
    b.insert(b.end(), s, s + strlen(s));
    return *this;
  }
  Buf &dt(int64_t jd, uint32_t ms, uint8_t spec = 1) { return i64(jd).u32(ms).u8(spec); }
  const uint8_t *data() const { return b.data(); }
  size_t size() const { return b.size(); }
};

inline Buf hdr(uint32_t type, const char *id = "WSJT-X", uint32_t schema = 3) {
  Buf h;
  h.u32(WSJTX_MAGIC).u32(schema).u32(type).str(id);
  return h;
}

inline Buf statusPkt(const char *id, uint64_t dial, const char *mode, bool tx, const char *dxCall = "", bool txEn = true) {
  Buf p = hdr(WSJTX_STATUS, id);
  p.u64(dial).str(mode).str(dxCall).str("-10").str(mode).boolean(txEn).boolean(tx).boolean(false).u32(1500).u32(1500);
  p.str("W2MXL").str("FN20").str("").boolean(false).str("").boolean(false).u8(0).u32(0xFFFFFFFFu).u32(15).str("Default");
  p.str(tx ? "CQ W2MXL FN20" : "");
  return p;
}

inline Buf decodePkt(const char *msg, int snr = -10, const char *id = "WSJT-X", bool isNew = true, bool low = false,
                     bool offAir = false) {
  Buf p = hdr(WSJTX_DECODE, id);
  p.boolean(isNew).u32(77655000).i32(snr).f64(0.2).u32(1234).str("~").str(msg).boolean(low).boolean(offAir);
  return p;
}

inline Buf loggedPkt(const char *call, uint64_t hz = 14075500, const char *id = "WSJT-X") {
  Buf p = hdr(WSJTX_QSO_LOGGED, id);
  p.dt(2461382, 77760000).str(call).str("EN52").u64(hz).str("FT8").str("-07").str("-12").str("100").str("").str("");
  p.dt(2461382, 77640000).str("").str("W2MXL").str("FN20").str("").str("").str("");
  return p;
}
