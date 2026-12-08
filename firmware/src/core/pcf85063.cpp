#include "pcf85063.h"

#include "timeutil.h"

static int bcd(uint8_t v, uint8_t mask) {
  v &= mask;
  if ((v & 0x0F) > 9 || (v >> 4) > 9) return -1;
  return (v >> 4) * 10 + (v & 0x0F);
}
static uint8_t toBcd(int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

bool pcfDecode(const uint8_t r[PCF_TIME_REGS], int64_t &epoch) {
  if (r[0] & 0x80) return false;   // OS: the oscillator stopped since the time was last set
  const int s = bcd(r[0], 0x7F), mi = bcd(r[1], 0x7F), h = bcd(r[2], 0x3F), d = bcd(r[3], 0x3F);
  const int mo = bcd(r[5], 0x1F), y = bcd(r[6], 0xFF);
  if (s < 0 || s > 59 || mi < 0 || mi > 59 || h < 0 || h > 23 || d < 1 || d > 31 || mo < 1 || mo > 12 || y < 0)
    return false;
  int yy, mm, dd;
  const int64_t days = daysFromCivil(2000 + y, mo, d);
  civilFromDays(days, yy, mm, dd);
  if (mm != mo || dd != d) return false;   // e.g. 31 February
  epoch = days * 86400 + h * 3600 + mi * 60 + s;
  return true;
}

bool pcfEncode(int64_t epoch, uint8_t r[PCF_TIME_REGS]) {
  const LocalTime t = utcTime(epoch);
  if (t.year < 2000 || t.year > 2099) return false;
  r[0] = toBcd(t.second);   // OS bit cleared
  r[1] = toBcd(t.minute);
  r[2] = toBcd(t.hour);
  r[3] = toBcd(t.day);
  r[4] = (uint8_t)t.wday;
  r[5] = toBcd(t.month);
  r[6] = toBcd(t.year - 2000);
  return true;
}
