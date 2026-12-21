#pragma once
// Sun, moon and location math for the board (ARCHITECTURE section 7, "board-side"). Portable, no libraries.
//
//   grid <-> lat/lon    Maidenhead locator, 4 or 6 characters; a locator means the CENTER of its square.
//   sun                 NOAA solar calculator equations (Meeus, Astronomical Algorithms ch. 25, low precision):
//                       declination + equation of time, iterated to the crossing of an altitude.
//                       rise/set -0.833 deg (refraction + semi-diameter), civil -6, nautical -12, astronomical -18.
//   grayline            sun between -6 and +6 degrees (civil twilight plus the same band above the horizon, about
//                       30 min either side of sunrise / sunset at mid latitudes).
//   moon                Paul Schlyter's "How to compute planetary positions" lunar theory (main perturbations,
//                       about 2 arcmin), rise/set at geocentric altitude h0 = 0.7275 * parallax - 0.5667 deg (Meeus
//                       ch. 15), illuminated fraction from the elongation (Meeus ch. 48).
//   geomagnetic lat.    centred-dipole approximation, north geomagnetic pole 80.7 N 72.7 W (IGRF-13, 2020-2025).
//   aurora chance       see auroraChance() below.
//
// Longitudes are degrees EAST (west negative), latitudes degrees north. Times are UTC epoch seconds. Tested in
// test/test_astro against U.S. Naval Observatory tables (test/gen/astro_cases.h).
#include <stddef.h>
#include <stdint.h>

// ---- Maidenhead -------------------------------------------------------------------------------------------
// "FN20" / "fn20AB": center of the square. false for anything else (wrong length or characters).
bool gridToLatLon(const char *grid, double &lat, double &lon);
// chars = 4 or 6 ("FN20" / "FN20ab"). false if lat/lon is out of range.
bool latLonToGrid(double lat, double lon, int chars, char *out, size_t n);
// Great-circle distance in km on a sphere of radius 6371 km (the "My station today" screen's farthest station).
double greatCircleKm(double lat1, double lon1, double lat2, double lon2);
// "43.16" / "-77.6" -> number in [lo, hi]; false if empty or not a plain decimal number.
bool parseDegrees(const char *s, double lo, double hi, double &out);

// ---- Sun ---------------------------------------------------------------------------------------------------
constexpr double SUN_RISESET_ALT = -0.833;
constexpr double SUN_CIVIL_ALT = -6.0;
constexpr double SUN_NAUTICAL_ALT = -12.0;
constexpr double SUN_ASTRO_ALT = -18.0;
constexpr double GRAYLINE_HIGH_ALT = 6.0;

double sunAltitude(int64_t epoch, double lat, double lon);   // degrees, geometric (no refraction)

enum class Crossing : uint8_t {
  Ok,           // `out` holds the time
  None,         // the sun crosses that altitude, but not in this direction on this local day
  AlwaysAbove,  // the sun stays above the altitude all day (polar day / white night)
  AlwaysBelow,  // the sun stays below it all day (polar night)
};
// The time the sun passes `altDeg` going up (rising) or down on the local day [dayStart, dayEnd) (epochs of local
// midnight and of the next local midnight, so DST days of 23 / 25 h work).
Crossing sunCrossing(int64_t dayStart, int64_t dayEnd, double lat, double lon, double altDeg, bool rising,
                     int64_t &out);

// Everything the sun screens need for one local day. A time is 0 when that event does not happen that day.
struct SunDay {
  int64_t rise = 0, set = 0;
  int64_t civilDawn = 0, civilDusk = 0;
  int64_t nauticalDawn = 0, nauticalDusk = 0;
  int64_t astroDawn = 0, astroDusk = 0;     // astronomical: morning dark ends / evening dark starts
  int64_t grayAmEnd = 0, grayPmStart = 0;   // sun at +6 deg: morning grayline ends / evening grayline starts
  bool alwaysUp = false, alwaysDown = false;   // no sunrise/sunset: polar day / polar night
};
SunDay sunDay(int64_t dayStart, int64_t dayEnd, double lat, double lon);

// A grayline window: morning (civil dawn .. sun at +6) or evening (sun at +6 .. civil dusk).
struct Window {
  int64_t start = 0, end = 0;
  bool valid() const { return end > start; }
};

// ---- Moon --------------------------------------------------------------------------------------------------
struct MoonPos {
  double lonEcl, latEcl;   // ecliptic longitude / latitude of date, degrees
  double ra, dec;          // degrees
  double distEr;           // distance in Earth radii
};
MoonPos moonPosition(int64_t epoch);
double moonAltitude(int64_t epoch, double lat, double lon);   // geocentric, degrees

struct MoonPhase {
  double angle;       // elongation east of the sun, 0..360: 0 new, 90 first quarter, 180 full, 270 last quarter
  double illum;       // illuminated fraction 0..1
  double ageDays;     // days since the last new moon
  int index;          // 0 new, 1 waxing crescent, 2 first quarter, 3 waxing gibbous, 4 full, 5 waning gibbous,
                      // 6 last quarter, 7 waning crescent, by illuminated fraction: new < 4 %, crescent < 40 %,
                      // quarter < 60 %, gibbous < 96 %, full >= 96 %
  bool waxing() const { return angle < 180.0; }
};
MoonPhase moonPhase(int64_t epoch);
// The next time (>= from) the elongation equals targetDeg (0 new, 90, 180 full, 270), within about a minute.
int64_t nextMoonPhase(int64_t from, double targetDeg);

struct MoonDay {
  int64_t rise = 0, set = 0;   // 0 = no such event that local day
  bool alwaysUp = false, alwaysDown = false;
};
MoonDay moonDay(int64_t dayStart, int64_t dayEnd, double lat, double lon);

// ---- Geomagnetic latitude and aurora -------------------------------------------------------------------------
constexpr double GEOMAG_POLE_LAT = 80.7;
constexpr double GEOMAG_POLE_LON = -72.7;
double geomagneticLatitude(double lat, double lon);

// Aurora chance at a place for a planetary K index. Rule (documented here, used by night_sky and space):
//   L = equatorward visibility limit in geomagnetic latitude.
//       Kp >= 5: L = 60 - 5 (Kp - 5)   (NOAA space weather scales: G1 about 60, G2 55, G3 50, G4 45, G5 40 deg)
//       Kp <  5: L = 65 - Kp           (quiet oval edge about 65 deg at Kp 0, joining the line above at Kp 5)
//   |geomagnetic latitude| >= L + 5 -> High (likely, high in the sky); >= L -> Medium (likely low on the poleward
//   horizon); >= L - 5 -> Low (possible, faint, best with a camera); else Unlikely.
enum class Aurora : uint8_t { Unlikely, Low, Medium, High };
double auroraLimitLat(double kp);
Aurora auroraChance(double geomagLat, double kp);
const char *auroraWord(Aurora a);   // "UNLIKELY" "LOW" "MEDIUM" "HIGH"
