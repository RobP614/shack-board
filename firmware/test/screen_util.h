#pragma once
// Shared by the screen test binaries (test_screens, test_phase4): golden frame compare, settings / clock / feed
// helpers, the bold-style checker (tools/mockups/check_bold.py) and the panel-edge rule (docs/LEGIBILITY.md 3).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include <initializer_list>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/colors.h"
#include "core/feeds.h"
#include "core/frame.h"
#include "core/settings.h"
#include "core/screens/views.h"

static const int64_t T_WX = 1796690520;    // 2026-12-07 19:42 EST (Monday)
static const int64_t T_SM = 1797278400;    // 2026-12-14 15:00 EST: the sun_moon mockup inputs (FN20)

static void assertFrameEquals(const uint8_t *expected, const Frame &f, const char *name) {
  int diffs = 0;
  char first[200] = "";
  size_t used = 0;
  for (int y = 0; y < FRAME_H; y++)
    for (int x = 0; x < FRAME_W; x++) {
      const uint8_t *e = &expected[(y * FRAME_W + x) * 3];
      const uint8_t *g = &f.rgb[(y * FRAME_W + x) * 3];
      if (memcmp(e, g, 3) != 0) {
        if (diffs < 4 && used < sizeof first - 60)
          used += snprintf(first + used, sizeof first - used, " (%d,%d) want %u,%u,%u got %u,%u,%u;", x, y, e[0], e[1],
                           e[2], g[0], g[1], g[2]);
        diffs++;
      }
    }
  if (diffs) {
    char msg[300];
    snprintf(msg, sizeof msg, "%s: %d px differ:%s", name, diffs, first);
    TEST_FAIL_MESSAGE(msg);
  }
}

static Clock clockAt(int64_t e) {
  Clock c;
  c.epoch = e;
  c.source = TimeSource::Ntp;
  return c;
}

static Settings settingsWith(const char *json) {
  SettingsStore st;
  if (json) {
    const SettingsStore::ApplyResult r = st.post(json, strlen(json));
    if (!r.ok) {
      std::string m = json;
      for (const SettingsError &e : r.errors) m += " | " + e.key + ": " + e.msg;
      TEST_FAIL_MESSAGE(m.c_str());
    }
  }
  return st.get();
}

static void feed(DataStore &d, FeedId id, const char *json, int64_t at, bool si = false) {
  FeedRunner r;
  FeedRequest q;
  q.id = id;
  q.siUnits = si;
  TEST_ASSERT_TRUE_MESSAGE(r.complete(d, q, 200, json, strlen(json), 0, at), json);
}

[[maybe_unused]] static void render(Frame &f, const ScreenDef &def, const Settings &s, const DataStore &d, int64_t at, int page = 0,
                   uint32_t ms = 0, bool demo = false) {
  const Clock c = clockAt(at);
  ScreenCtx ctx{s, c, d, ms, demo};
  ctx.page = page;
  f.clear(0x123456);
  def.render(f, ctx);
}

template <size_t N>
static void setStr(char (&dst)[N], const char *s) {
  snprintf(dst, N, "%s", s);
}

// ---------------------------------------------------------------- the bold checker (tools/mockups/check_bold.py)
// No single-pixel lit shapes: an isolated lit pixel, or a horizontal / vertical run of >= 3 lit pixels with no
// similar-colored neighbour across it. Dim pixels (max channel < 120: 35 % bars, dark grey) are background; same-color
// areas of 60 px or more are flat fields (bars), so glyph gaps inside them are not shapes.
struct BoldFail {
  int x, y;
  const char *why;
};
static std::vector<BoldFail> checkBold(const Frame &f) {
  const int W = FRAME_W, H = FRAME_H;
  auto px = [&](int x, int y) { return f.get(x, y); };
  auto lit = [](uint32_t c) { return rgbR(c) >= 120 || rgbG(c) >= 120 || rgbB(c) >= 120; };
  auto sim = [&](uint32_t a, uint32_t b) {
    if (!lit(b)) return false;
    const int d0 = abs((int)rgbR(a) - (int)rgbR(b)), d1 = abs((int)rgbG(a) - (int)rgbG(b)),
              d2 = abs((int)rgbB(a) - (int)rgbB(b));
    return d0 <= 60 && d1 <= 60 && d2 <= 60;
  };
  std::vector<bool> seen(W * H, false), member(W * H, false);
  std::set<uint32_t> fields;
  for (int y0 = 0; y0 < H; y0++)
    for (int x0 = 0; x0 < W; x0++) {
      if (seen[y0 * W + x0] || !lit(px(x0, y0))) continue;
      const uint32_t col = px(x0, y0);
      std::vector<std::pair<int, int>> stack{{x0, y0}}, comp{{x0, y0}};
      seen[y0 * W + x0] = true;
      while (!stack.empty()) {
        const auto p = stack.back();
        stack.pop_back();
        static const int D[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto &d : D) {
          const int nx = p.first + d[0], ny = p.second + d[1];
          if (nx >= 0 && nx < W && ny >= 0 && ny < H && !seen[ny * W + nx] && px(nx, ny) == col) {
            seen[ny * W + nx] = true;
            stack.push_back({nx, ny});
            comp.push_back({nx, ny});
          }
        }
      }
      if (comp.size() >= 60) {
        fields.insert(col);
        for (const auto &p : comp) member[p.second * W + p.first] = true;
      }
    }
  auto background = [&](int x, int y) {
    if (member[y * W + x]) return true;
    if (!fields.count(px(x, y))) return false;
    for (int yy = y - 1; yy <= y + 1; yy++)
      for (int xx = x - 1; xx <= x + 1; xx++)
        if (xx >= 0 && xx < W && yy >= 0 && yy < H && px(xx, yy) == 0) return false;
    return true;
  };
  auto s = [&](int x, int y, int dx, int dy) {
    const int nx = x + dx, ny = y + dy;
    return nx >= 0 && nx < W && ny >= 0 && ny < H && sim(px(x, y), px(nx, ny));
  };
  auto keep = [&](int x, int y) { return lit(px(x, y)) && !background(x, y); };
  std::vector<BoldFail> bad;
  std::vector<bool> vert(W * H, false), horz(W * H, false);
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      if (!keep(x, y)) continue;
      vert[y * W + x] = s(x, y, 0, -1) || s(x, y, 0, 1);
      horz[y * W + x] = s(x, y, -1, 0) || s(x, y, 1, 0);
      if (!vert[y * W + x] && !horz[y * W + x]) bad.push_back({x, y, "isolated pixel"});
    }
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W;) {
      if (keep(x, y) && !vert[y * W + x] && horz[y * W + x]) {
        const int x0 = x;
        while (x < W && keep(x, y) && !vert[y * W + x] && horz[y * W + x]) x++;
        if (x - x0 >= 3) bad.push_back({x0, y, "1-px horizontal line"});
      } else {
        x++;
      }
    }
  for (int x = 0; x < W; x++)
    for (int y = 0; y < H;) {
      if (keep(x, y) && !horz[y * W + x] && vert[y * W + x]) {
        const int y0 = y;
        while (y < H && keep(x, y) && !horz[y * W + x] && vert[y * W + x]) y++;
        if (y - y0 >= 3) bad.push_back({x, y0, "1-px vertical line"});
      } else {
        y++;
      }
    }
  return bad;
}

static void assertBold(const Frame &f, const char *name) {
  const std::vector<BoldFail> bad = checkBold(f);
  if (!bad.empty()) {
    char msg[200];
    snprintf(msg, sizeof msg, "%s: %u bold violations, first at x=%d y=%d: %s", name, (unsigned)bad.size(), bad[0].x,
             bad[0].y, bad[0].why);
    TEST_FAIL_MESSAGE(msg);
  }
}

// docs/LEGIBILITY.md section 3: 1 px clear of the left and right edges, except bars and rails. A lit (>= 120) pixel
// in column 0 or 63 that is not part of a full-height rail is text or an icon touching the edge.
// rails: full-width bars (severe rails, the ON AIR banner). pointerOk: the decodes 'me' row pointer, part of its row
// bar, may touch the left edge (v2.py decodes()).
static void assertEdges(const Frame &f, const char *name, bool rails, bool pointerOk = false) {
  if (rails) return;
  for (int y = 0; y < FRAME_H; y++)
    for (int x : {0, FRAME_W - 1}) {
      const uint32_t c = f.get(x, y);
      if (pointerOk && x == 0 && c == COLOR_YELLOW) continue;
      if (rgbR(c) >= 120 || rgbG(c) >= 120 || rgbB(c) >= 120) {
        char msg[120];
        snprintf(msg, sizeof msg, "%s: lit pixel on the panel edge at x=%d y=%d", name, x, y);
        TEST_FAIL_MESSAGE(msg);
      }
    }
}
