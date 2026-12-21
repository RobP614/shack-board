#include "astro.h"

#include <math.h>
#include <stdio.h>

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double RAD = PI / 180.0;
constexpr double DEG = 180.0 / PI;
constexpr double SYNODIC_DAYS = 29.530588853;
constexpr double MEAN_ELONG_RATE = 360.0 / SYNODIC_DAYS;   // deg per day

double jdOf(double epoch) { return epoch / 86400.0 + 2440587.5; }
double norm360(double x) {
  x = fmod(x, 360.0);
  return x < 0 ? x + 360.0 : x;
}
double norm180(double x) {   // [-180, 180)
  x = norm360(x + 180.0);
  return x - 180.0;
}
double sind(double d) { return sin(d * RAD); }
double cosd(double d) { return cos(d * RAD); }

struct SunState {
  double decl;     // deg
  double eotMin;   // equation of time, minutes
  double appLon;   // apparent ecliptic longitude, deg
  double distAu;
};

// NOAA solar calculator equations (Meeus ch. 25, low accuracy, about 0.01 deg).
SunState sunState(double jd) {
  const double T = (jd - 2451545.0) / 36525.0;
  const double L0 = norm360(280.46646 + T * (36000.76983 + T * 0.0003032));
  const double M = 357.52911 + T * (35999.05029 - 0.0001537 * T);
  const double e = 0.016708634 - T * (0.000042037 + 0.0000001267 * T);
  const double C = sind(M) * (1.914602 - T * (0.004817 + 0.000014 * T)) + sind(2 * M) * (0.019993 - 0.000101 * T) +
                   sind(3 * M) * 0.000289;
  const double trueLon = L0 + C;
  const double v = M + C;
  const double R = (1.000001018 * (1 - e * e)) / (1 + e * cosd(v));
  const double omega = 125.04 - 1934.136 * T;
  const double appLon = trueLon - 0.00569 - 0.00478 * sind(omega);
  const double eps0 = 23.0 + (26.0 + (21.448 - T * (46.815 + T * (0.00059 - T * 0.001813))) / 60.0) / 60.0;
  const double eps = eps0 + 0.00256 * cosd(omega);
  SunState s;
  s.decl = asin(sind(eps) * sind(appLon)) * DEG;
  const double y = tan(eps / 2 * RAD) * tan(eps / 2 * RAD);
  s.eotMin = 4.0 * DEG *
             (y * sind(2 * L0) - 2 * e * sind(M) + 4 * e * y * sind(M) * cosd(2 * L0) - 0.5 * y * y * sind(4 * L0) -
              1.25 * e * e * sind(2 * M));
  s.appLon = norm360(appLon);
  s.distAu = R;
  return s;
}

// True solar hour angle, degrees in [-180, 180): 0 at the sun's transit.
double sunHourAngle(double epoch, double lon, double eotMin) {
  double utcMin = fmod(epoch, 86400.0);
  if (utcMin < 0) utcMin += 86400.0;
  utcMin /= 60.0;
  return norm180((utcMin + eotMin + 4.0 * lon) / 4.0 - 180.0);
}

double altitudeFrom(double lat, double decl, double ha) {
  const double s = sind(lat) * sind(decl) + cosd(lat) * cosd(decl) * cosd(ha);
  return asin(s < -1 ? -1 : s > 1 ? 1 : s) * DEG;
}

double gmstDeg(double jd) {
  const double T = (jd - 2451545.0) / 36525.0;
  return norm360(280.46061837 + 360.98564736629 * (jd - 2451545.0) + T * T * (0.000387933 - T / 38710000.0));
}

int64_t roundEpoch(double t) { return (int64_t)floor(t + 0.5); }

}  // namespace

// ---------------------------------------------------------------- Maidenhead
double greatCircleKm(double lat1, double lon1, double lat2, double lon2) {
  const double r = RAD;
  const double dl = (lat2 - lat1) * r, dn = (lon2 - lon1) * r;
  const double a = sin(dl / 2) * sin(dl / 2) + cos(lat1 * r) * cos(lat2 * r) * sin(dn / 2) * sin(dn / 2);
  return 2 * 6371.0 * atan2(sqrt(a), sqrt(1 - a > 0 ? 1 - a : 0));
}

static char up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

bool gridToLatLon(const char *g, double &lat, double &lon) {
  if (!g) return false;
  size_t n = 0;
  while (g[n]) n++;
  if (n != 4 && n != 6) return false;
  const char a = up(g[0]), b = up(g[1]);
  if (a < 'A' || a > 'R' || b < 'A' || b > 'R') return false;
  if (g[2] < '0' || g[2] > '9' || g[3] < '0' || g[3] > '9') return false;
  double lo = (a - 'A') * 20.0 - 180.0 + (g[2] - '0') * 2.0;
  double la = (b - 'A') * 10.0 - 90.0 + (g[3] - '0') * 1.0;
  if (n == 4) {
    lo += 1.0;
    la += 0.5;
  } else {
    const char c = up(g[4]), d = up(g[5]);
    if (c < 'A' || c > 'X' || d < 'A' || d > 'X') return false;
    lo += (c - 'A') * (2.0 / 24.0) + 1.0 / 24.0;   // subsquare 5' x 2.5'
    la += (d - 'A') * (1.0 / 24.0) + 0.5 / 24.0;
  }
  lat = la;
  lon = lo;
  return true;
}

bool latLonToGrid(double lat, double lon, int chars, char *out, size_t n) {
  if (!out || n < (size_t)chars + 1 || (chars != 4 && chars != 6)) return false;
  if (!(lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180)) return false;
  double x = lon + 180.0, y = lat + 90.0;
  if (x >= 360.0) x = 360.0 - 1e-9;
  if (y >= 180.0) y = 180.0 - 1e-9;
  const int fx = (int)(x / 20), fy = (int)(y / 10);
  const int sx = (int)(fmod(x, 20.0) / 2), sy = (int)fmod(y, 10.0);
  out[0] = (char)('A' + fx);
  out[1] = (char)('A' + fy);
  out[2] = (char)('0' + sx);
  out[3] = (char)('0' + sy);
  if (chars == 6) {
    out[4] = (char)('a' + (int)(fmod(x, 2.0) * 12.0));
    out[5] = (char)('a' + (int)(fmod(y, 1.0) * 24.0));
  }
  out[chars] = 0;
  return true;
}

bool parseDegrees(const char *s, double lo, double hi, double &out) {
  if (!s || !*s) return false;
  const char *p = s;
  if (*p == '-' || *p == '+') p++;
  int digits = 0, dots = 0;
  for (const char *q = p; *q; q++) {
    if (*q >= '0' && *q <= '9') digits++;
    else if (*q == '.') dots++;
    else return false;
  }
  if (!digits || dots > 1) return false;
  double v = 0, scale = 0;
  for (const char *q = p; *q; q++) {
    if (*q == '.') {
      scale = 1;
      continue;
    }
    if (scale > 0) {
      scale /= 10;
      v += (*q - '0') * scale;
    } else {
      v = v * 10 + (*q - '0');
    }
  }
  if (*s == '-') v = -v;
  if (v < lo || v > hi) return false;
  out = v;
  return true;
}

// ---------------------------------------------------------------- sun
double sunAltitude(int64_t epoch, double lat, double lon) {
  const SunState s = sunState(jdOf((double)epoch));
  return altitudeFrom(lat, s.decl, sunHourAngle((double)epoch, lon, s.eotMin));
}

Crossing sunCrossing(int64_t dayStart, int64_t dayEnd, double lat, double lon, double altDeg, bool rising,
                     int64_t &out) {
  // the sun's transit nearest the middle of the local day
  double transit = (dayStart + dayEnd) / 2.0;
  for (int i = 0; i < 3; i++) {
    const SunState s = sunState(jdOf(transit));
    transit -= sunHourAngle(transit, lon, s.eotMin) * 240.0;
  }
  double t = transit;
  for (int i = 0; i < 6; i++) {
    const SunState s = sunState(jdOf(t));
    const double c = (sind(altDeg) - sind(lat) * sind(s.decl)) / (cosd(lat) * cosd(s.decl));
    if (c > 1 || c < -1) {   // decide on the transit's declination (the day as a whole)
      const SunState st = sunState(jdOf(transit));
      const double ct = (sind(altDeg) - sind(lat) * sind(st.decl)) / (cosd(lat) * cosd(st.decl));
      if (ct > 1) return Crossing::AlwaysBelow;
      if (ct < -1) return Crossing::AlwaysAbove;
      return c > 1 ? Crossing::AlwaysBelow : Crossing::AlwaysAbove;
    }
    const double H = acos(c) * DEG;
    const double target = rising ? -H : H;
    t += norm180(target - sunHourAngle(t, lon, s.eotMin)) * 240.0;
  }
  out = roundEpoch(t);
  if (out < dayStart || out >= dayEnd) return Crossing::None;
  return Crossing::Ok;
}

SunDay sunDay(int64_t dayStart, int64_t dayEnd, double lat, double lon) {
  SunDay d;
  int64_t t;
  auto get = [&](double alt, bool rising, int64_t &slot) -> Crossing {
    const Crossing c = sunCrossing(dayStart, dayEnd, lat, lon, alt, rising, t);
    slot = c == Crossing::Ok ? t : 0;
    return c;
  };
  const Crossing r = get(SUN_RISESET_ALT, true, d.rise);
  get(SUN_RISESET_ALT, false, d.set);
  d.alwaysUp = r == Crossing::AlwaysAbove;
  d.alwaysDown = r == Crossing::AlwaysBelow;
  get(SUN_CIVIL_ALT, true, d.civilDawn);
  get(SUN_CIVIL_ALT, false, d.civilDusk);
  get(SUN_NAUTICAL_ALT, true, d.nauticalDawn);
  get(SUN_NAUTICAL_ALT, false, d.nauticalDusk);
  get(SUN_ASTRO_ALT, true, d.astroDawn);
  get(SUN_ASTRO_ALT, false, d.astroDusk);
  get(GRAYLINE_HIGH_ALT, true, d.grayAmEnd);
  get(GRAYLINE_HIGH_ALT, false, d.grayPmStart);
  return d;
}

// ---------------------------------------------------------------- moon
MoonPos moonPosition(int64_t epoch) {
  const double d = jdOf((double)epoch) - 2451543.5;   // Schlyter's day number (2000 Jan 0.0 UT)
  const double N = norm360(125.1228 - 0.0529538083 * d);
  const double i = 5.1454;
  const double w = norm360(318.0634 + 0.1643573223 * d);
  const double a = 60.2666;
  const double e = 0.054900;
  const double M = norm360(115.3654 + 13.0649929509 * d);
  double E = M + DEG * e * sind(M) * (1.0 + e * cosd(M));
  for (int k = 0; k < 5; k++) E = E - (E - DEG * e * sind(E) - M) / (1 - e * cosd(E));
  const double xv = a * (cosd(E) - e), yv = a * sqrt(1 - e * e) * sind(E);
  const double v = atan2(yv, xv) * DEG;
  double r = sqrt(xv * xv + yv * yv);
  const double xh = r * (cosd(N) * cosd(v + w) - sind(N) * sind(v + w) * cosd(i));
  const double yh = r * (sind(N) * cosd(v + w) + cosd(N) * sind(v + w) * cosd(i));
  const double zh = r * (sind(v + w) * sind(i));
  double lon = atan2(yh, xh) * DEG;
  double lat = atan2(zh, sqrt(xh * xh + yh * yh)) * DEG;
  // perturbations
  const double Ms = norm360(356.0470 + 0.9856002585 * d);
  const double ws = 282.9404 + 4.70935e-5 * d;
  const double Ls = Ms + ws;
  const double Lm = N + w + M;
  const double Mm = M;
  const double D = Lm - Ls;
  const double F = Lm - N;
  lon += -1.274 * sind(Mm - 2 * D) + 0.658 * sind(2 * D) - 0.186 * sind(Ms) - 0.059 * sind(2 * Mm - 2 * D) -
         0.057 * sind(Mm - 2 * D + Ms) + 0.053 * sind(Mm + 2 * D) + 0.046 * sind(2 * D - Ms) + 0.041 * sind(Mm - Ms) -
         0.035 * sind(D) - 0.031 * sind(Mm + Ms) - 0.015 * sind(2 * F - 2 * D) + 0.011 * sind(Mm - 4 * D);
  lat += -0.173 * sind(F - 2 * D) - 0.055 * sind(Mm - F - 2 * D) - 0.046 * sind(Mm + F - 2 * D) +
         0.033 * sind(F + 2 * D) + 0.017 * sind(2 * Mm + F);
  r += -0.58 * cosd(Mm - 2 * D) - 0.46 * cosd(2 * D);
  MoonPos p;
  p.lonEcl = norm360(lon);
  p.latEcl = lat;
  p.distEr = r;
  const double ecl = 23.4393 - 3.563e-7 * d;
  const double xe = cosd(lat) * cosd(lon);
  const double ye = cosd(ecl) * cosd(lat) * sind(lon) - sind(ecl) * sind(lat);
  const double ze = sind(ecl) * cosd(lat) * sind(lon) + cosd(ecl) * sind(lat);
  p.ra = norm360(atan2(ye, xe) * DEG);
  p.dec = atan2(ze, sqrt(xe * xe + ye * ye)) * DEG;
  return p;
}

double moonAltitude(int64_t epoch, double lat, double lon) {
  const MoonPos p = moonPosition(epoch);
  const double ha = gmstDeg(jdOf((double)epoch)) + lon - p.ra;
  return altitudeFrom(lat, p.dec, ha);
}

static double elongation(int64_t epoch) {
  const MoonPos m = moonPosition(epoch);
  const SunState s = sunState(jdOf((double)epoch));
  return norm360(m.lonEcl - s.appLon);
}

int64_t nextMoonPhase(int64_t from, double targetDeg) {
  double t = from + norm360(targetDeg - elongation(from)) / MEAN_ELONG_RATE * 86400.0;
  for (int k = 0; k < 8; k++) t += norm180(targetDeg - elongation(roundEpoch(t))) / MEAN_ELONG_RATE * 86400.0;
  return roundEpoch(t);
}

MoonPhase moonPhase(int64_t epoch) {
  MoonPhase ph;
  const MoonPos m = moonPosition(epoch);
  const SunState s = sunState(jdOf((double)epoch));
  ph.angle = norm360(m.lonEcl - s.appLon);
  // Meeus 48.2 / 48.3: geocentric elongation psi, phase angle i, k = (1 + cos i) / 2
  const double cpsi = cosd(m.latEcl) * cosd(m.lonEcl - s.appLon);
  const double psi = acos(cpsi < -1 ? -1 : cpsi > 1 ? 1 : cpsi);
  const double Rkm = s.distAu * 149597870.7, Dkm = m.distEr * 6378.14;
  const double iang = atan2(Rkm * sin(psi), Dkm - Rkm * cos(psi));
  ph.illum = (1 + cos(iang)) / 2;
  double t0 = epoch - ph.angle / MEAN_ELONG_RATE * 86400.0;   // last new moon
  for (int k = 0; k < 8; k++) t0 += norm180(-elongation(roundEpoch(t0))) / MEAN_ELONG_RATE * 86400.0;
  ph.ageDays = (epoch - t0) / 86400.0;
  if (ph.ageDays < 0) ph.ageDays += SYNODIC_DAYS;
  // icon bucket by illuminated fraction (looks right on a 9 px disk): new < 4 %, crescent < 40 %, quarter < 60 %,
  // gibbous < 96 %, full; waxing = 1..3, waning = 5..7
  const int band = ph.illum < 0.04 ? 0 : ph.illum < 0.40 ? 1 : ph.illum < 0.60 ? 2 : ph.illum < 0.96 ? 3 : 4;
  ph.index = (band == 0 || band == 4 || ph.waxing()) ? band : 8 - band;
  return ph;
}

// f(t) = geocentric altitude - h0; rise/set = sign changes, found on a 10-minute grid then refined by bisection.
static double moonF(int64_t t, double lat, double lon) {
  const MoonPos p = moonPosition(t);
  const double ha = gmstDeg(jdOf((double)t)) + lon - p.ra;
  const double h0 = 0.7275 * asin(1.0 / p.distEr) * DEG - 0.5667;
  return altitudeFrom(lat, p.dec, ha) - h0;
}

MoonDay moonDay(int64_t dayStart, int64_t dayEnd, double lat, double lon) {
  MoonDay d;
  const int64_t step = 600;
  int64_t t0 = dayStart;
  double f0 = moonF(t0, lat, lon);
  bool anyAbove = f0 > 0, anyBelow = f0 <= 0;
  while (t0 < dayEnd) {
    int64_t t1 = t0 + step;
    if (t1 > dayEnd) t1 = dayEnd;
    const double f1 = moonF(t1, lat, lon);
    if (f1 > 0) anyAbove = true;
    else anyBelow = true;
    if ((f0 <= 0) != (f1 <= 0)) {
      const bool rising = f1 > 0;
      int64_t a = t0, b = t1;
      double fa = f0;
      while (b - a > 5) {
        const int64_t m = (a + b) / 2;
        const double fm = moonF(m, lat, lon);
        if ((fm <= 0) == (fa <= 0)) {
          a = m;
          fa = fm;
        } else {
          b = m;
        }
      }
      const int64_t ev = (a + b) / 2;
      if (ev >= dayStart && ev < dayEnd) {
        if (rising && !d.rise) d.rise = ev;
        if (!rising && !d.set) d.set = ev;
      }
    }
    t0 = t1;
    f0 = f1;
  }
  d.alwaysUp = anyAbove && !anyBelow;
  d.alwaysDown = anyBelow && !anyAbove;
  return d;
}

// ---------------------------------------------------------------- geomagnetic / aurora
double geomagneticLatitude(double lat, double lon) {
  const double s = sind(lat) * sind(GEOMAG_POLE_LAT) + cosd(lat) * cosd(GEOMAG_POLE_LAT) * cosd(lon - GEOMAG_POLE_LON);
  return asin(s < -1 ? -1 : s > 1 ? 1 : s) * DEG;
}

double auroraLimitLat(double kp) {
  if (kp < 0) kp = 0;
  if (kp > 9) kp = 9;
  return kp >= 5 ? 60.0 - 5.0 * (kp - 5.0) : 65.0 - kp;
}

Aurora auroraChance(double geomagLat, double kp) {
  const double L = auroraLimitLat(kp), m = fabs(geomagLat);
  if (m >= L + 5) return Aurora::High;
  if (m >= L) return Aurora::Medium;
  if (m >= L - 5) return Aurora::Low;
  return Aurora::Unlikely;
}

const char *auroraWord(Aurora a) {
  switch (a) {
    case Aurora::High: return "HIGH";
    case Aurora::Medium: return "MEDIUM";
    case Aurora::Low: return "LOW";
    case Aurora::Unlikely: break;
  }
  return "UNLIKELY";
}
