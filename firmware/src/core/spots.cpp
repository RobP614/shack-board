#include "spots.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "frame.h"
#include "settings.h"
#include "wsjtx.h"

// ---------------------------------------------------------------- identity, freshness, watch
static uint32_t fnv(uint32_t h, const char *s) {
  for (; s && *s; s++) {
    h ^= (uint8_t)*s;
    h *= 16777619u;
  }
  return h;
}

uint32_t spotKey(const Spot &s) {
  char khz[16];
  snprintf(khz, sizeof khz, "|%u|", (unsigned)((s.freqKhz10 + 5) / 10));
  return fnv(fnv(fnv(2166136261u, s.call), khz), s.ref);
}

bool spotFresh(const Spot &s, int64_t now, int maxAgeMin) {
  if (!epochPlausible(now) || s.time <= 0) return false;
  return s.time <= now + 300 && now - s.time <= (int64_t)maxAgeMin * 60;
}

static bool isParkRef(const char *s) { return s && strchr(s, '-') != nullptr; }   // "US-1234" (schema pattern)

bool potaWatched(const Spot &s, const Settings &st, bool *park) {
  bool call = false, ref = false;
  for (const std::string &w : st.potaWatch) {
    if (isParkRef(w.c_str())) ref |= s.ref[0] && !strcmp(w.c_str(), s.ref);
    else call |= sameStation(s.call, w.c_str());
  }
  // The relay matched: another park of a multi-park activation, or a call form. Trusted only while there is a watch
  // list (a list just emptied on the setup page must not alert from the last reply's flags).
  if (!call && !ref && s.relayWatch && !st.potaWatch.empty()) {
    bool anyPark = false;
    for (const std::string &w : st.potaWatch) anyPark |= isParkRef(w.c_str());
    ref = anyPark;
    call = !anyPark;
  }
  if (park) *park = ref && !call;
  return call || ref;
}

static bool startsWith(const char *s, const std::string &p) { return !p.empty() && !strncmp(s, p.c_str(), p.size()); }

bool dxWatched(const Spot &s, const Settings &st) {
  if (s.relayWatch && !(st.dxWatchCalls.empty() && st.watchCalls.empty() && st.dxWatchDxcc.empty())) return true;
  for (const std::vector<std::string> *l : {&st.dxWatchCalls, &st.watchCalls})
    for (const std::string &w : *l)
      if (sameStation(s.call, w.c_str())) return true;
  char part[16];
  dxccPart(s.call, part, sizeof part);
  for (const std::string &p : st.dxWatchDxcc)
    if (startsWith(part, p)) return true;
  return false;
}

bool spotWatched(SpotKind k, const Spot &s, const Settings &st) {
  return k == SpotKind::Pota ? potaWatched(s, st) : dxWatched(s, st);
}

static void newestFirst(const Spot **g, int n) {   // insertion sort: stable, at most 20
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && g[j]->time > g[j - 1]->time; j--) {
      const Spot *t = g[j];
      g[j] = g[j - 1];
      g[j - 1] = t;
    }
}

int orderedSpots(SpotKind k, const SpotList &l, const Settings &st, int64_t now, const Spot *out[SPOTS_MAX]) {
  const Spot *watched[SPOTS_MAX], *rest[SPOTS_MAX];
  int nw = 0, nr = 0;
  for (int i = 0; i < l.n && i < SPOTS_MAX; i++) {
    const Spot &s = l.s[i];
    if (!spotFresh(s, now, st.maxSpotAgeMin)) continue;
    if (spotWatched(k, s, st)) watched[nw++] = &s;
    else rest[nr++] = &s;
  }
  newestFirst(watched, nw);
  newestFirst(rest, nr);
  int n = 0;
  for (int i = 0; i < nw; i++) out[n++] = watched[i];
  for (int i = 0; i < nr; i++) out[n++] = rest[i];
  return n;
}

// ---------------------------------------------------------------- rings and cycles
bool KeyRing::has(uint32_t key) const {
  for (int i = 0; i < n; i++)
    if (k[i] == key) return true;
  return false;
}

void KeyRing::add(uint32_t key) {
  if (has(key)) return;
  k[next] = key;
  next = (next + 1) % SPOT_WATCH_RING;
  if (n < SPOT_WATCH_RING) n++;
}

bool SpotCycle::advance(const Spot *const *ordered, int n) {
  if (n <= 0) {
    have = false;
    return false;
  }
  for (int round = 0; round < 2; round++) {
    for (int i = 0; i < n; i++) {
      const uint32_t key = spotKey(*ordered[i]);
      bool seen = false;
      for (int j = 0; j < nShown && !seen; j++) seen = shown[j] == key;
      if (seen) continue;
      if (nShown == SPOTS_MAX) {   // keys of spots that left the list: forget the oldest
        memmove(shown, shown + 1, sizeof shown[0] * (SPOTS_MAX - 1));
        nShown--;
      }
      shown[nShown++] = key;
      cur = *ordered[i];
      have = true;
      return true;
    }
    nShown = 0;   // every listed spot has had its turn: a new round
  }
  return false;
}

// ---------------------------------------------------------------- text
void spotFreqText(uint32_t freqKhz10, char *out, size_t n) {
  const uint32_t khz = (freqKhz10 + 5) / 10;
  snprintf(out, n, "%u.%03u", (unsigned)(khz / 1000), (unsigned)(khz % 1000));
}

void spotAgeText(int minutes, char *out, size_t n) {
  if (minutes < 1) snprintf(out, n, "JUST NOW");
  else if (minutes < 60) snprintf(out, n, "%d MIN AGO", minutes);
  else snprintf(out, n, "%d HR AGO", minutes / 60);
}

static int tw(const std::string &s) { return textWidth(s.c_str()); }

static std::string upper(const char *s) {
  std::string r(s ? s : "");
  for (char &c : r)
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
  return r;
}

static bool endsWith(const std::string &s, const char *suf) {
  const size_t k = strlen(suf);
  return s.size() >= k && s.compare(s.size() - k, k, suf) == 0;
}

void fitDxCall(const char *call, char *out, size_t n, int maxW) {
  std::string c(call ? call : "");
  static const char *const PORTABLE[] = {"/P", "/M", "/MM", "/AM", "/QRP"};
  for (const char *suf : PORTABLE)
    if (tw(c) > maxW && endsWith(upper(c.c_str()), suf)) c.resize(c.size() - strlen(suf));
  while (!c.empty() && tw(c) > maxW) c.pop_back();
  snprintf(out, n, "%s", c.c_str());
}

// v2.py DX_SHORT: normalised name (upper case, no '.', '&' -> AND) -> short form; every value fits 62 px.
static const struct {
  const char *name, *shortForm;
} DX_SHORT[] = {
    {"UNITED STATES", "USA"}, {"UNITED STATES OF AMERICA", "USA"}, {"FED REP OF GERMANY", "GERMANY"},
    {"FEDERAL REPUBLIC OF GERMANY", "GERMANY"}, {"EUROPEAN RUSSIA", "RUSSIA EU"}, {"ASIATIC RUSSIA", "RUSSIA AS"},
    {"REPUBLIC OF KOREA", "S KOREA"}, {"SOUTH KOREA", "S KOREA"}, {"DPR OF KOREA", "N KOREA"},
    {"NORTH KOREA", "N KOREA"}, {"DEM REP OF THE CONGO", "DR CONGO"},
    {"DEMOCRATIC REPUBLIC OF THE CONGO", "DR CONGO"}, {"REPUBLIC OF THE CONGO", "CONGO"},
    {"CENTRAL AFRICAN REPUBLIC", "C AFRICA"}, {"CENTRAL AFRICAN REP", "C AFRICA"}, {"UNITED ARAB EMIRATES", "UAE"},
    {"BOSNIA-HERZEGOVINA", "BOSNIA"}, {"BOSNIA AND HERZEGOVINA", "BOSNIA"}, {"CZECH REPUBLIC", "CZECHIA"},
    {"SLOVAK REPUBLIC", "SLOVAKIA"}, {"DOMINICAN REP", "DOMINICAN"}, {"DOMINICAN REPUBLIC", "DOMINICAN"},
    {"NETHERLANDS", "NETHERLND"}, {"SWITZERLAND", "SWISS"}, {"PHILIPPINES", "PHILIPPINE"}, {"AFGHANISTAN", "AFGHAN"},
    {"LIECHTENSTEIN", "LIECHTNSTN"}, {"MOZAMBIQUE", "MOZAMBIQ"}, {"KYRGYZSTAN", "KYRGYZ"},
    {"TURKMENISTAN", "TURKMEN"}, {"NEW ZEALAND", "N ZEALAND"}, {"EL SALVADOR", "SALVADOR"},
    {"SOUTH AFRICA", "S AFRICA"}, {"NORTHERN IRELAND", "N IRELAND"}, {"SAUDI ARABIA", "SAUDI"},
    {"SOV MIL ORDER OF MALTA", "SMOM"}, {"SOVEREIGN MILITARY ORDER OF MALTA", "SMOM"},
    {"UNITED NATIONS HQ", "UN HQ"}, {"UK BASE AREAS ON CYPRUS", "UK CYPRUS"},
    {"UK SOVEREIGN BASE AREAS ON CYPRUS", "UK CYPRUS"}, {"PAPUA NEW GUINEA", "PAPUA NG"},
    {"BRUNEI DARUSSALAM", "BRUNEI"}, {"FEDERATED STATES OF MICRONESIA", "MICRONESIA"}, {"MICRONESIA", "MICRONESIA"},
    {"EQUATORIAL GUINEA", "EQ GUINEA"}, {"GUINEA-BISSAU", "G-BISSAU"}, {"COTE D'IVOIRE", "IVORY CST"},
    {"SIERRA LEONE", "S LEONE"}, {"BURKINA FASO", "BURKINA"}, {"REPUBLIC OF SOUTH SUDAN", "S SUDAN"},
    {"SOUTH SUDAN", "S SUDAN"}, {"REPUBLIC OF KOSOVO", "KOSOVO"}, {"NORTH MACEDONIA", "MACEDONIA"},
    {"TIMOR - LESTE", "TIMOR"}, {"TIMOR-LESTE", "TIMOR"}, {"VATICAN CITY", "VATICAN"},
    {"FRANZ JOSEF LAND", "FJ LAND"}, {"GUANTANAMO BAY", "GITMO"}, {"WESTERN SAHARA", "W SAHARA"},
    {"FRENCH POLYNESIA", "F POLYNESA"}, {"FRENCH GUIANA", "F GUIANA"}, {"NEW CALEDONIA", "N CALEDNIA"},
    {"TRISTAN DA CUNHA AND GOUGH ISLANDS", "TRISTAN"}, {"PRINCE EDWARD AND MARION ISLANDS", "MARION IS"},
    {"AMSTERDAM AND ST PAUL ISLANDS", "AMSTERDAM"}, {"ST PIERRE AND MIQUELON", "ST PIERRE"},
    {"SAN FELIX AND SAN AMBROSIO", "SAN FELIX"}, {"COCOS (KEELING) ISLANDS", "COCOS K"},
    {"COCOS KEELING ISLANDS", "COCOS K"}, {"MINAMI TORISHIMA", "MINAMI TOR"}, {"REVILLAGIGEDO", "REVILLA"},
    {"LORD HOWE ISLAND", "LORD HOWE"}, {"MACQUARIE ISLAND", "MACQUARIE"}, {"CHESTERFIELD ISLANDS", "CHESTERFLD"},
    {"JUAN FERNANDEZ ISLANDS", "FERNANDEZ"}, {"SOUTH SHETLAND ISLANDS", "S SHETLAND"},
    {"SOUTH SANDWICH ISLANDS", "S SANDWICH"}, {"SOUTH GEORGIA ISLAND", "S GEORGIA"},
    {"SOUTH ORKNEY ISLANDS", "S ORKNEY"}, {"NORTHERN MARIANA ISLANDS", "MARIANAS"},
    {"ANDAMAN AND NICOBAR ISLANDS", "ANDAMAN"}, {"LAKSHADWEEP ISLANDS", "LAKSHADWP"},
    {"INTERNATIONAL TELECOMMUNICATION UNION HQ", "ITU HQ"}, {"PUERTO RICO", "PTO RICO"},
    {"AMERICAN SAMOA", "AM SAMOA"}, {"BRITISH VIRGIN ISLANDS", "BR VIRGIN"}, {"SINT MAARTEN", "ST MAARTEN"},
    {"ST BARTHELEMY", "ST BARTS"}, {"NZ SUBANTARCTIC ISLANDS", "NZ SUBANT"}, {"JUAN DE NOVA, EUROPA", "J DE NOVA"},
    {"JUAN DE NOVA", "J DE NOVA"}, {"MARKET REEF", "MARKET RF"}, {"SCARBOROUGH REEF", "SCARBORO"},
    {"MARTINIQUE", "MARTINIQ"}, {"FERNANDO DE NORONHA", "NORONHA"}, {"MONTENEGRO", "MONTENGRO"},
    {"KALININGRAD", "KALININGRD"},
};
static const struct {
  const char *word, *shortForm;
} DX_WORDS[] = {{"ISLANDS", "IS"},  {"ISLAND", "IS"},  {"SAINT", "ST"},      {"REPUBLIC", "REP"}, {"NORTH", "N"},
                {"SOUTH", "S"},     {"EAST", "E"},     {"WEST", "W"},        {"NORTHERN", "N"},   {"SOUTHERN", "S"},
                {"EASTERN", "E"},   {"WESTERN", "W"},  {"CENTRAL", "C"},     {"FEDERAL", "FED"},  {"DEMOCRATIC", "DEM"},
                {"MOUNT", "MT"},    {"ARCHIPELAGO", "ARCH"}};
static const char *const DX_LEAD[] = {"FED REP OF ", "DEM REP OF ", "REP OF ", "REPUBLIC OF ", "KINGDOM OF ", "THE "};

static std::vector<std::string> words(const std::string &s) {   // str.split()
  std::vector<std::string> w;
  size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && isspace((unsigned char)s[i])) i++;
    size_t j = i;
    while (j < s.size() && !isspace((unsigned char)s[j])) j++;
    if (j > i) w.push_back(s.substr(i, j - i));
    i = j;
  }
  return w;
}

static std::string join(const std::vector<std::string> &w) {
  std::string r;
  for (size_t i = 0; i < w.size(); i++) r += (i ? " " : "") + w[i];
  return r;
}

static std::string strip(const std::string &s) {
  size_t a = 0, b = s.size();
  while (a < b && isspace((unsigned char)s[a])) a++;
  while (b > a && isspace((unsigned char)s[b - 1])) b--;
  return s.substr(a, b - a);
}

// v2.py country_norm(): upper case, & -> AND, '.' removed, single spaces.
static std::string countryNorm(const char *name) {
  std::string s;
  for (const char *p = name ? name : ""; *p; p++) {
    if (*p == '.') continue;
    if (*p == '&') s += "AND";
    else s += (*p >= 'a' && *p <= 'z') ? (char)(*p - 32) : *p;
  }
  return join(words(s));
}

static bool isVowel(char c) { return c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U'; }

// v2.py _drop_vowel(): remove the last vowel inside the longest word (not its first or last letter).
static std::string dropVowel(const std::string &s) {
  std::vector<std::string> ws = words(s);
  if (ws.empty()) return s.empty() ? s : s.substr(0, s.size() - 1);
  size_t i = 0;
  for (size_t k = 1; k < ws.size(); k++)
    if (ws[k].size() > ws[i].size()) i = k;   // Python max(): the first of the longest
  std::string &w = ws[i];
  for (int j = (int)w.size() - 2; j > 0; j--)
    if (isVowel(w[(size_t)j])) {
      w.erase((size_t)j, 1);
      return join(ws);
    }
  return s.substr(0, s.size() - 1);
}

static bool innerVowel(const std::string &s) {
  for (const std::string &w : words(s))
    for (size_t j = 1; j + 1 < w.size(); j++)
      if (isVowel(w[j])) return true;
  return false;
}

static std::string rsplitHead(const std::string &s) {   // s.rsplit(" ", 1)[0]
  const size_t sp = s.rfind(' ');
  return sp == std::string::npos ? s : s.substr(0, sp);
}

static bool danglingWord(const std::string &w) {
  return w == "OF" || w == "DE" || w == "DA" || w == "DU" || w == "THE" || w == "AND" || w == "ON";
}

void countryShort(const char *name, char *out, size_t n, int maxW) {
  std::string s = countryNorm(name);
  for (const auto &e : DX_SHORT)
    if (s == e.name) {
      snprintf(out, n, "%s", e.shortForm);
      return;
    }
  if (tw(s) > maxW) {
    const size_t comma = s.find(',');
    if (comma != std::string::npos) s = strip(s.substr(0, comma));
    std::vector<std::string> ws = words(s);
    for (std::string &w : ws)
      for (const auto &e : DX_WORDS)
        if (w == e.word) {
          w = e.shortForm;
          break;
        }
    s = join(ws);
    for (const char *lead : DX_LEAD)
      if (s.compare(0, strlen(lead), lead) == 0 && tw(s) > maxW) s = s.substr(strlen(lead));
    const size_t open = s.find('(');
    if (open != std::string::npos && tw(s) > maxW) {
      const size_t close = s.find(')');
      s = close != std::string::npos ? join(words(s.substr(0, open) + s.substr(close + 1))) : strip(s.substr(0, open));
    }
    const size_t andAt = s.find(" AND ");
    if (andAt != std::string::npos && tw(s) > maxW) s = s.substr(0, andAt);
    while (words(s).size() >= 3 && tw(s) > maxW) {
      s = rsplitHead(s);
      while (s.find(' ') != std::string::npos && danglingWord(words(s).back())) s = rsplitHead(s);
    }
    const std::vector<std::string> w = words(s);
    if (tw(s) > maxW && w.size() == 2 && (w[1] == "IS" || w[1] == "RF")) s = w[0];   // CLIPPERTON IS -> CLIPPERTON
    while (tw(s) > maxW && innerVowel(s)) s = dropVowel(s);
    while (!s.empty() && tw(s) > maxW) s.pop_back();
  }
  snprintf(out, n, "%s", s.c_str());
}
