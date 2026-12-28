// Host tests for the comfort chart's outline, version 2 (Mike, 2026-12-10): the tilted box fitted to
// the survey's answers, lone warm answers, the textbook fallback, edge naming and corners, the
// thresholds and their strength, the chip fallback, misses, and degenerate inputs. Build and run
// (Git Bash, from the firmware folder):
//   g++ -std=c++17 -O1 -Wall -Wextra -I tcomm/src tests/test_comfort_fit.cpp
//       tcomm/src/core/*.cpp -o "$LOCALAPPDATA/tcomm/host/test_comfort_fit.exe"
//   (one command; split here for reading)
#include "core/comfort_fit.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace tc;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond)                                                          \
  do {                                                                       \
    if (cond) g_pass++;                                                      \
    else {                                                                   \
      g_fail++;                                                              \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
    }                                                                        \
  } while (0)
#define NEAR(a, b, tol) CHECK(std::fabs((double)(a) - (double)(b)) <= (tol))

// The survey's real answers as of 2026-12-08 (33 lines; only the columns the chart reads).
static const char kReal[] =
    "n,date,time,clock_sure,part_of_day,weekday,month,season,inside_f,inside_rh,answer,arrow,sent,status,"
    "upstairs_f,upstairs_rh,outside_f,outside_rh,removed\n"
    "1,2026-11-06,16:00,1,EVENING,Fri,Nov,FALL,70.1,55.8,JUST_RIGHT,,,,,,,,\n"
    "2,2026-11-06,17:21,1,EVENING,Fri,Nov,FALL,68.7,55.4,TOO_WARM,,,,,,,,\n"
    "3,2026-11-07,06:47,1,MORNING,Sat,Nov,FALL,69.5,54.0,TOO_WARM,,,,,,,,\n"
    "4,2026-11-07,06:48,1,MORNING,Sat,Nov,FALL,69.6,53.5,JUST_RIGHT,,,,,,,,\n"
    "5,2026-11-07,09:07,1,MORNING,Sat,Nov,FALL,70.7,51.4,TOO_WARM,,,,,,,,\n"
    "6,2026-11-07,21:55,1,EVENING,Sat,Nov,FALL,69.1,50.6,JUST_RIGHT,,,,,,,,\n"
    "7,2026-11-08,08:42,1,MORNING,Sun,Nov,FALL,69.3,45.8,JUST_RIGHT,,,,,,,,\n"
    "8,2026-11-08,12:48,1,MIDDAY,Sun,Nov,FALL,70.1,46.9,TOO_COOL,,,,,,,,\n"
    "9,2026-11-09,17:33,1,EVENING,Mon,Nov,FALL,70.6,46.9,TOO_WARM,,,,,,,,\n"
    "10,2026-11-10,21:28,1,EVENING,Tue,Nov,FALL,69.4,45.0,JUST_RIGHT,,,,,,,,\n"
    "11,2026-11-11,09:01,1,MORNING,Wed,Nov,FALL,70.1,49.1,JUST_RIGHT,,,,,,,,\n"
    "12,2026-11-11,21:59,1,EVENING,Wed,Nov,FALL,69.4,48.3,JUST_RIGHT,,,,,,,,\n"
    "13,2026-11-12,11:33,1,MIDDAY,Thu,Nov,FALL,71.4,47.9,TOO_WARM,,,,,,,,\n"
    "14,2026-11-14,06:16,1,MORNING,Sat,Nov,FALL,69.1,42.8,JUST_RIGHT,,,,,,,,\n"
    "15,2026-11-14,20:09,1,EVENING,Sat,Nov,FALL,69.8,41.3,TOO_WARM,,,,,,,,\n"
    "16,2026-11-16,20:37,1,EVENING,Mon,Nov,FALL,68.8,41.6,JUST_RIGHT,,,,,,,,\n"
    "17,2026-11-18,21:46,1,EVENING,Wed,Nov,FALL,69.0,41.3,JUST_RIGHT,,,,,,,,\n"
    "18,2026-11-19,08:05,1,MORNING,Thu,Nov,FALL,68.0,39.7,JUST_RIGHT,,,,,,,,\n"
    "19,2026-11-20,06:22,1,MORNING,Fri,Nov,FALL,67.8,41.0,TOO_COOL,,,,,,,,\n"
    "20,2026-11-20,08:07,1,MORNING,Fri,Nov,FALL,68.3,39.3,JUST_RIGHT,,,,,,,,\n"
    "21,2026-11-20,18:32,1,EVENING,Fri,Nov,FALL,69.6,42.3,JUST_RIGHT,,,,,,,,\n"
    "22,2026-11-21,11:16,1,MIDDAY,Sat,Nov,FALL,70.8,42.6,TOO_WARM,,,,,,,,\n"
    "23,2026-11-21,18:55,1,EVENING,Sat,Nov,FALL,69.4,42.8,JUST_RIGHT,,,,,,,,\n"
    "24,2026-11-22,07:19,1,MORNING,Sun,Nov,FALL,68.2,46.2,JUST_RIGHT,,,,,,,,\n"
    "25,2026-11-22,14:22,1,MIDDAY,Sun,Nov,FALL,68.9,48.2,JUST_RIGHT,,,,,,,,\n"
    "26,2026-11-24,07:45,1,MORNING,Tue,Nov,FALL,69.2,46.6,JUST_RIGHT,,,,,,,,\n"
    "27,2026-11-27,22:25,1,NIGHT,Fri,Nov,FALL,68.0,44.8,JUST_RIGHT,,,,,,,,\n"
    "28,2026-11-29,08:14,1,MORNING,Sun,Nov,FALL,69.1,43.5,TOO_COOL,,,,,,,,\n"
    "29,2026-11-30,10:35,1,MIDDAY,Mon,Nov,FALL,69.9,47.8,JUST_RIGHT,,,,,,,,\n"
    "30,2026-11-30,21:57,1,EVENING,Mon,Nov,FALL,70.9,43.3,TOO_WARM,,,,,,,,\n"
    "31,2026-12-02,15:44,1,MIDDAY,Wed,Dec,WINTER,70.2,42.6,TOO_COOL,,,,,,,,\n"
    "32,2026-12-05,22:15,1,NIGHT,Sat,Dec,WINTER,71.1,51.3,TOO_WARM,,,,,,,,\n"
    "33,2026-12-08,06:26,1,MORNING,Tue,Dec,WINTER,68.8,48.3,JUST_RIGHT,,,,,,,,\n";

static std::vector<ComfortPoint> parse(const char *text) {
  size_t len = std::strlen(text);
  std::vector<ComfortPoint> v((size_t)comfort_count_lines(text, len));
  int n = comfort_parse(text, len, v.data(), (int)v.size());
  v.resize((size_t)n);
  return v;
}

// A point made by hand: temperature F and RH percent as the survey would have stored them.
static ComfortPoint pt(uint32_t n, float t_f, float rh, Feel f, int part = 0) {
  ComfortPoint p{};
  p.n = n;
  p.t = (int16_t)std::lround(t_f * 10);
  p.h = (uint16_t)std::lround(rh * 10);
  p.feel = (uint8_t)f;
  p.part = (uint8_t)part;
  p.weekday = 0xFF;
  return p;
}
// The RH that puts temperature t at moisture w (gr/lb), by halving.
static float rh_for(float t, float w) {
  float lo = 0, hi = 100;
  for (int i = 0; i < 40; i++) {
    float mid = (lo + hi) / 2;
    if (grains_per_lb(t, mid) < w) lo = mid;
    else hi = mid;
  }
  return (lo + hi) / 2;
}
// A point placed at temperature t (F) and moisture w (gr/lb), stored in tenths as the survey does.
static ComfortPoint tw(uint32_t n, float t, float w, Feel f, int part = 0) { return pt(n, t, rh_for(t, w), f, part); }
// A point on the line of constant effective temperature te, at moisture w.
static ComfortPoint te_at(uint32_t n, float te, float w, Feel f, int part = 0) {
  return tw(n, te - kFitSlope * (w - 50), w, f, part);
}
// Where a point lies along an edge's normal (u = T, v = W / 6).
static float xn(const FitEdge &e, float t, float w) { return t * e.nu + w / kFitGrPerF * e.nv; }
static float xn(const FitEdge &e, const ComfortPoint &p) {
  float t = p.t / 10.0f;
  return xn(e, t, grains_per_lb(t, p.h / 10.0f));
}
static float gr_of(const ComfortPoint &p) { return grains_per_lb(p.t / 10.0f, p.h / 10.0f); }

// "Just right" answers along a line at deg degrees from the u axis through (cu, cv) in fit units:
// count of them from -len to +len, alternately wid either side of the line.
static void line_cloud(std::vector<ComfortPoint> &v, float deg, int count, float len, float wid, int part = 0,
                       float cu = 69.0f, float cv = 8.0f) {
  float c = std::cos(deg / 57.29578f), s = std::sin(deg / 57.29578f);
  for (int i = 0; i < count; i++) {
    float along = -len + 2 * len * i / (count - 1), across = (i % 2) ? wid : -wid;
    float u = cu + along * c - across * s, w = (cv + along * s + across * c) * kFitGrPerF;
    v.push_back(tw((uint32_t)v.size() + 1, u, w, Feel::JustRight, part));
  }
}

static bool fin(float x) { return std::isfinite(x); }
static bool finite_fit(const ComfortFit &f) {
  bool ok = fin(f.au) && fin(f.av) && fin(f.angle_deg);
  for (int e = 0; e < 4; e++) ok = ok && fin(f.edge[e].nu) && fin(f.edge[e].nv) && fin(f.edge[e].th);
  return ok;
}
static bool finite_outline(const ComfortOutline &o) {
  const OutlineEdge *E[4] = {&o.top, &o.right, &o.bottom, &o.left};
  for (const OutlineEdge *e : E)
    for (int i = 0; i < kOutlineMaxPts; i++)
      if (!fin(e->t[i]) || !fin(e->g[i])) return false;
  return true;
}

// The shape rules every box must keep: edge naming by the outward normals, the colours, which edges
// are long, and the outline's corners and their order.
static void check_shape(const ComfortFit &f) {
  CHECK(f.have);
  CHECK(finite_fit(f));
  NEAR(f.au * f.au + f.av * f.av, 1, 1e-5);
  CHECK(f.av >= 0);
  const FitEdge &T = f.edge[kEdgeTop], &R = f.edge[kEdgeRight], &B = f.edge[kEdgeBottom], &L = f.edge[kEdgeLeft];
  for (int e = 0; e < 4; e++) NEAR(f.edge[e].nu * f.edge[e].nu + f.edge[e].nv * f.edge[e].nv, 1, 1e-5);
  // Named by the box's own axes at every tilt: top = +a (the upper end), right = +c (the warmer long
  // side, c = a turned toward +u), bottom = -a, left = -c.
  NEAR(T.nu, f.au, 1e-6);
  NEAR(T.nv, f.av, 1e-6);
  NEAR(R.nu, f.av, 1e-6);
  NEAR(R.nv, -f.au, 1e-6);
  CHECK(R.nu > 0);  // the right edge faces warmer
  NEAR(B.nu, -T.nu, 1e-6);
  NEAR(B.nv, -T.nv, 1e-6);
  NEAR(L.nu, -R.nu, 1e-6);
  NEAR(L.nv, -R.nv, 1e-6);
  NEAR(T.nu * R.nu + T.nv * R.nv, 0, 1e-5);
  // The four normals are +-a and +-c.
  for (int e = 0; e < 4; e++) {
    float along = f.edge[e].nu * f.au + f.edge[e].nv * f.av;
    CHECK(f.edge[e].long_side ? std::fabs(along) < 1e-4f : std::fabs(std::fabs(along) - 1) < 1e-4f);
  }
  CHECK(!T.long_side && !B.long_side && R.long_side && L.long_side);
  CHECK(T.warm && R.warm && !B.warm && !L.warm);
  // Never inside out.
  CHECK(T.th >= -B.th - 1e-4f && R.th >= -L.th - 1e-4f);

  ComfortOutline o;
  CHECK(comfort_outline(f, o));
  CHECK(finite_outline(o));
  CHECK(o.top.n == 2 && o.right.n == 2 && o.bottom.n == 2 && o.left.n == 2);
  // top and bottom left to right, left and right bottom to top.
  CHECK(o.top.t[0] <= o.top.t[1] && o.bottom.t[0] <= o.bottom.t[1]);
  CHECK(o.left.g[0] <= o.left.g[1] && o.right.g[0] <= o.right.g[1]);
  // The corners are shared: top-left, top-right, bottom-right, bottom-left.
  NEAR(o.top.t[0], o.left.t[1], 1e-3);
  NEAR(o.top.g[0], o.left.g[1], 1e-3);
  NEAR(o.top.t[1], o.right.t[1], 1e-3);
  NEAR(o.top.g[1], o.right.g[1], 1e-3);
  NEAR(o.bottom.t[1], o.right.t[0], 1e-3);
  NEAR(o.bottom.g[1], o.right.g[0], 1e-3);
  NEAR(o.bottom.t[0], o.left.t[0], 1e-3);
  NEAR(o.bottom.g[0], o.left.g[0], 1e-3);
  // Each edge lies on its own line.
  const OutlineEdge *E[4] = {&o.top, &o.right, &o.bottom, &o.left};
  for (int e = 0; e < 4; e++) {
    for (int i = 0; i < 2; i++) NEAR(xn(f.edge[e], E[e]->t[i], E[e]->g[i]), f.edge[e].th, 1e-3);
    CHECK(E[e]->strength == f.edge[e].strength);
  }
  // The middle is inside; just past each edge's middle is not, just short of it is.
  float mt = (o.top.t[0] + o.top.t[1] + o.bottom.t[0] + o.bottom.t[1]) / 4;
  float mg = (o.top.g[0] + o.top.g[1] + o.bottom.g[0] + o.bottom.g[1]) / 4;
  CHECK(comfort_fit_inside(f, mt, mg));
  for (int e = 0; e < 4; e++) {
    float et = (E[e]->t[0] + E[e]->t[1]) / 2, eg = (E[e]->g[0] + E[e]->g[1]) / 2;
    CHECK(!comfort_fit_inside(f, et + 0.01f * f.edge[e].nu, eg + 0.01f * f.edge[e].nv * kFitGrPerF));
    CHECK(comfort_fit_inside(f, et - 0.01f * f.edge[e].nu, eg - 0.01f * f.edge[e].nv * kFitGrPerF));
  }
}

// At least half of the "just right" answers are inside every edge fitted from this chip.
static void check_median_rule(const std::vector<ComfortPoint> &v, int chip, const ComfortFit &f) {
  for (int e = 0; e < 4; e++) {
    if (f.edge[e].from_all) continue;
    int jr = 0, in = 0;
    for (const ComfortPoint &p : v) {
      if (!chart_point_shown(p, chip) || p.feel != (uint8_t)Feel::JustRight) continue;
      jr++;
      if (xn(f.edge[e], p) <= f.edge[e].th + 1e-4f) in++;
    }
    CHECK(2 * in >= jr);
  }
}

static void print_fit(const char *what, const ComfortFit &f) {
  static const char *name[4] = {"top", "right", "bottom", "left"};
  static const char *str[3] = {"none", "weak", "strong"};
  std::printf("  %s: %s axis %.2f deg, %u just right, %u outliers\n", what, f.tilted ? "tilted" : "textbook",
              f.angle_deg, f.just_right, f.outliers);
  for (int e = 0; e < 4; e++)
    std::printf("    %-6s %-4s %s side, %u complaints, %u wrong, %s%s\n", name[e], f.edge[e].warm ? "red" : "blue",
                f.edge[e].long_side ? "long " : "short", f.edge[e].complaints, f.edge[e].wrong,
                str[f.edge[e].strength], f.edge[e].from_all ? " (from ALL)" : "");
}

// ---- tests ------------------------------------------------------------------------------------

static void test_te() {
  NEAR(comfort_te(70, 50), 70, 1e-6);
  NEAR(comfort_te(70, 60), 70.44, 1e-4);
  NEAR(comfort_te(70, 40), 69.56, 1e-4);
}

static void test_real_answers() {
  std::vector<ComfortPoint> v = parse(kReal);
  int n = (int)v.size();
  CHECK(n == 33);
  ComfortFit f = comfort_fit(v.data(), n, 0);
  check_shape(f);
  check_median_rule(v, 0, f);
  CHECK(f.tilted);
  CHECK(f.just_right == 20);
  // Mike's long side, (67.53, 44.77) to (70.10, 62.19), in fit units.
  double mike = std::atan2((62.19 - 44.77) / kFitGrPerF, 70.10 - 67.53) * 57.29577951308232;
  double diff = std::fabs(f.angle_deg - mike);
  CHECK(diff <= 15);
  int misses = comfort_fit_misses(v.data(), n, 0, f);
  CHECK(misses <= 6);
  // Nov 6, 68.7 F 55.4 %, "too warm": a lone warm answer, and the only one.
  int lone = 0, nov6 = -1;
  for (int i = 0; i < n; i++) {
    if (v[i].n == 2) nov6 = i;
    lone += comfort_lone_warm(v.data(), n, 0, i);
  }
  CHECK(nov6 >= 0 && v[nov6].t == 687 && v[nov6].feel == (uint8_t)Feel::TooWarm);
  CHECK(comfort_lone_warm(v.data(), n, 0, nov6));
  CHECK(lone == 1 && f.outliers == 1);
  // Leaving it out changes nothing: it was never in the fit.
  std::vector<ComfortPoint> w = v;
  w[nov6].removed = true;
  ComfortFit g = comfort_fit(w.data(), n, 0);
  CHECK(g.outliers == 0);
  for (int e = 0; e < 4; e++) NEAR(g.edge[e].th, f.edge[e].th, 1e-5);
  CHECK(comfort_fit_misses(w.data(), n, 0, g) == misses);
  int jr_in = 0;
  for (const ComfortPoint &p : v)
    if (p.feel == (uint8_t)Feel::JustRight && comfort_fit_inside(f, p.t / 10.0f, gr_of(p))) jr_in++;
  CHECK(jr_in >= 18);

  ComfortOutline o;
  comfort_outline(f, o);
  print_fit("real ALL", f);
  std::printf("  real corners (F, gr/lb): TL (%.2f, %.2f) -> TR (%.2f, %.2f) -> BR (%.2f, %.2f) -> BL (%.2f, %.2f)\n",
              o.top.t[0], o.top.g[0], o.top.t[1], o.top.g[1], o.bottom.t[1], o.bottom.g[1], o.bottom.t[0],
              o.bottom.g[0]);
  std::printf("  Mike's corners:          (67.53, 44.77) -> (70.10, 62.19) -> (70.44, 54.22) -> (68.15, 36.17)\n");
  std::printf("  real: long axis %.2f deg, Mike's %.2f deg (%.2f apart); %d misses of %d, %u outlier\n", f.angle_deg,
              mike, diff, misses, n, f.outliers);
  for (int i = 0; i < n; i++) {
    const ComfortPoint &p = v[i];
    bool in = comfort_fit_inside(f, p.t / 10.0f, gr_of(p));
    bool lone_i = comfort_lone_warm(v.data(), n, 0, i);
    bool jr = p.feel == (uint8_t)Feel::JustRight;
    std::vector<ComfortPoint> one(1, p);
    int miss = lone_i ? 0 : comfort_fit_misses(one.data(), 1, 0, f);
    if (lone_i || miss)
      std::printf("    #%u %.1f F %.1f gr/lb %s: %s\n", p.n, p.t / 10.0, gr_of(p),
                  jr ? "just right" : (p.feel <= 1 ? "warm" : "cool"),
                  lone_i ? "lone warm answer" : (in ? "miss, inside" : "miss, outside"));
  }
}

static void test_textbook_fallback() {
  // A round cloud of twelve "just right" answers: no tilt to read, the textbook box.
  std::vector<ComfortPoint> v;
  for (int i = 0; i < 12; i++) {
    float a = i * 30 / 57.29578f;
    v.push_back(tw((uint32_t)i + 1, 69 + 0.8f * std::cos(a), (8 + 0.8f * std::sin(a)) * kFitGrPerF, Feel::JustRight));
  }
  v.push_back(te_at(20, 72, 50, Feel::TooWarm));
  v.push_back(te_at(21, 73, 52, Feel::TooWarm));
  v.push_back(te_at(22, 66, 48, Feel::TooCool));
  ComfortFit f = comfort_fit(v.data(), (int)v.size(), 0);
  check_shape(f);
  CHECK(!f.tilted);
  float len = std::sqrt(kFitSlope * kFitGrPerF * kFitSlope * kFitGrPerF + 1);
  NEAR(f.au, -kFitSlope * kFitGrPerF / len, 1e-5);
  NEAR(f.av, 1 / len, 1e-5);
  NEAR(f.angle_deg, 104.79, 0.05);
  // v1's look: the long sides are the left and right, slanted along constant Te; top and bottom
  // are the short ends, straight now.
  CHECK(f.edge[kEdgeRight].long_side && f.edge[kEdgeLeft].long_side && !f.edge[kEdgeTop].long_side);
  ComfortOutline o;
  CHECK(comfort_outline(f, o));
  NEAR(comfort_te(o.right.t[0], o.right.g[0]), comfort_te(o.right.t[1], o.right.g[1]), 1e-3);
  NEAR(comfort_te(o.left.t[0], o.left.g[0]), comfort_te(o.left.t[1], o.left.g[1]), 1e-3);
  CHECK(o.right.t[0] > o.right.t[1]);  // leaning back as it climbs
  CHECK(f.edge[kEdgeRight].complaints == 2 && f.edge[kEdgeLeft].complaints == 1);
  CHECK(comfort_fit_misses(v.data(), (int)v.size(), 0, f) == 0);

  // Seven "just right" answers along a line: too few to tilt. Eight: tilted.
  std::vector<ComfortPoint> s7, s8;
  line_cloud(s7, 50, 7, 2, 0.1f);
  line_cloud(s8, 50, 8, 2, 0.1f);
  ComfortFit f7 = comfort_fit(s7.data(), (int)s7.size(), 0), f8 = comfort_fit(s8.data(), (int)s8.size(), 0);
  check_shape(f7);
  check_shape(f8);
  CHECK(!f7.tilted);
  CHECK(f8.tilted);
  NEAR(f8.angle_deg, 50, 2);

  // The elongation rule: a cross, 1 long one way. Across 0.5: ratio about 4, tilted; across 0.8:
  // about 1.6, textbook.
  for (int k = 0; k < 2; k++) {
    float across = k == 0 ? 0.5f : 0.8f;
    float c = std::cos(50 / 57.29578f), s = std::sin(50 / 57.29578f);
    std::vector<ComfortPoint> x;
    float al[4] = {-1, -0.5f, 0.5f, 1};
    for (int i = 0; i < 4; i++) {
      float d = al[i];
      x.push_back(tw((uint32_t)x.size() + 1, 69 + d * c, (8 + d * s) * kFitGrPerF, Feel::JustRight));
      float e = d * across;
      x.push_back(tw((uint32_t)x.size() + 1, 69 - e * s, (8 + e * c) * kFitGrPerF, Feel::JustRight));
    }
    ComfortFit fx = comfort_fit(x.data(), (int)x.size(), 0);
    check_shape(fx);
    CHECK(fx.tilted == (k == 0));
  }
}

static void test_tilt_clamp() {
  struct Case {
    float deg, want;
  } cases[] = {{0, 20}, {10, 20}, {30, 30}, {48, 48}, {60, 60}, {85, 80}, {90, 80},
               {100, 80}, {120, 80}, {150, 20}, {175, 20}};
  for (const Case &c : cases) {
    std::vector<ComfortPoint> v;
    line_cloud(v, c.deg, 9, 2, 0.1f);
    ComfortFit f = comfort_fit(v.data(), (int)v.size(), 0);
    check_shape(f);
    CHECK(f.tilted);
    NEAR(f.angle_deg, c.want, (c.want == 20 || c.want == 80) ? 0.01 : 2.0);
    CHECK(f.au > 0 && f.av > 0);  // up and to the right
  }
  // A perfectly upright line (one temperature, many moistures): straight up clamps to 80.
  std::vector<ComfortPoint> v;
  for (int i = 0; i < 10; i++) v.push_back(tw((uint32_t)i + 1, 69.0f, 38 + 2.0f * i, Feel::JustRight));
  ComfortFit f = comfort_fit(v.data(), (int)v.size(), 0);
  check_shape(f);
  CHECK(f.tilted);
  NEAR(f.angle_deg, 80, 0.01);
}

static void test_lone_warm() {
  // At 50 gr/lb, Te is the temperature.
  std::vector<ComfortPoint> v = {te_at(1, 68.0f, 50, Feel::JustRight), te_at(2, 69.0f, 50, Feel::JustRight),
                                 te_at(3, 70.0f, 50, Feel::JustRight), te_at(4, 70.5f, 50, Feel::JustRight),
                                 te_at(5, 69.6f, 50, Feel::TooWarm),   te_at(6, 69.2f, 50, Feel::TooWarm),
                                 te_at(7, 69.3f, 50, Feel::MuchTooHot), te_at(8, 66.0f, 50, Feel::TooCool),
                                 te_at(9, 60.0f, 50, Feel::MuchTooCold)};
  int n = (int)v.size();
  CHECK(!comfort_lone_warm(v.data(), n, 0, 4));  // only 70.5 is 0.75 warmer
  CHECK(comfort_lone_warm(v.data(), n, 0, 5));   // 70.0 and 70.5 are
  CHECK(!comfort_lone_warm(v.data(), n, 0, 6));  // 70.0 is only 0.70 warmer
  CHECK(!comfort_lone_warm(v.data(), n, 0, 7));  // cool answers never are
  CHECK(!comfort_lone_warm(v.data(), n, 0, 8));
  CHECK(!comfort_lone_warm(v.data(), n, 0, 0));  // nor "just right" ones
  CHECK(!comfort_lone_warm(v.data(), n, 0, -1) && !comfort_lone_warm(v.data(), n, 0, n));
  CHECK(!comfort_lone_warm(nullptr, 0, 0, 0));
  // A removed "just right" doesn't count.
  std::vector<ComfortPoint> r = v;
  r[3].removed = true;
  CHECK(!comfort_lone_warm(r.data(), n, 0, 5));
  // Only the chip's answers count.
  std::vector<ComfortPoint> c = v;
  c[5].part = 1;
  CHECK(comfort_lone_warm(c.data(), n, 0, 5));
  CHECK(!comfort_lone_warm(c.data(), n, 2, 5));  // the MORNING chip has no "just right" answers
  CHECK(!comfort_lone_warm(c.data(), n, 1, 5));  // not shown with NIGHT

  // A lone warm answer doesn't move the edges and isn't a miss.
  std::vector<ComfortPoint> base = {te_at(1, 68.0f, 50, Feel::JustRight), te_at(2, 69.0f, 50, Feel::JustRight),
                                    te_at(3, 70.0f, 50, Feel::JustRight), te_at(4, 70.5f, 50, Feel::JustRight),
                                    te_at(5, 72.0f, 50, Feel::TooWarm),   te_at(6, 73.0f, 50, Feel::TooWarm),
                                    te_at(7, 74.0f, 50, Feel::TooWarm),   te_at(8, 66.0f, 50, Feel::TooCool)};
  ComfortFit f0 = comfort_fit(base.data(), (int)base.size(), 0);
  std::vector<ComfortPoint> with = base;
  with.push_back(te_at(9, 69.2f, 50, Feel::TooWarm));
  ComfortFit f1 = comfort_fit(with.data(), (int)with.size(), 0);
  check_shape(f0);
  check_shape(f1);
  CHECK(f0.outliers == 0 && f1.outliers == 1);
  for (int e = 0; e < 4; e++) {
    NEAR(f1.edge[e].th, f0.edge[e].th, 1e-5);
    CHECK(f1.edge[e].complaints == f0.edge[e].complaints);
  }
  CHECK(comfort_fit_misses(base.data(), (int)base.size(), 0, f0) == 0);
  CHECK(comfort_fit_misses(with.data(), (int)with.size(), 0, f1) == 0);
  // The same answer when it isn't lone (one warmer "just right" removed) does count.
  with[3].removed = true;
  ComfortFit f2 = comfort_fit(with.data(), (int)with.size(), 0);
  CHECK(f2.outliers == 0);
  int comp = 0;
  for (int e = 0; e < 4; e++)
    if (f2.edge[e].warm) comp += f2.edge[e].complaints;
  CHECK(comp == 4);
}

static void test_one_sided_and_strength() {
  // A tilted cloud with warm complaints only, beyond its lower right long side: 1, 2, 3 and 4 of them.
  for (int k = 1; k <= 4; k++) {
    std::vector<ComfortPoint> v;
    line_cloud(v, 55, 12, 2, 0.15f);
    float c = std::cos(55 / 57.29578f), s = std::sin(55 / 57.29578f);
    for (int i = 0; i < k; i++) {
      // High on the cloud: low down, a warm answer would be lone (the dots above are warmer).
      float along = 0.4f + 0.4f * i, out = 1.0f + 0.2f * i;  // +c is (sin, -cos)
      float u = 69 + along * c + out * s, w = (8 + along * s - out * c) * kFitGrPerF;
      v.push_back(tw((uint32_t)v.size() + 1, u, w, Feel::TooWarm));
    }
    ComfortFit f = comfort_fit(v.data(), (int)v.size(), 0);
    check_shape(f);
    check_median_rule(v, 0, f);
    CHECK(f.tilted);
    const FitEdge &R = f.edge[kEdgeRight];
    CHECK(R.long_side);  // 55 degrees: the right edge is the lower right long side
    CHECK(R.complaints == k);
    CHECK(R.strength == (k >= kFitStrongComplaints ? kFitStrong : kFitWeak));
    CHECK(R.wrong == 0);
    // The other edges have no complaints: kFitNoDataMargin past the dots, no strength.
    for (int e : {kEdgeTop, kEdgeBottom, kEdgeLeft}) {
      float mx = -1e9f;
      for (const ComfortPoint &p : v)
        if (p.feel == (uint8_t)Feel::JustRight) mx = std::fmax(mx, xn(f.edge[e], p));
      NEAR(f.edge[e].th, mx + kFitNoDataMargin, 1e-4);
      CHECK(f.edge[e].complaints == 0 && f.edge[e].strength == kFitNone);
    }
    CHECK(comfort_fit_misses(v.data(), (int)v.size(), 0, f) == 0);
    for (const ComfortPoint &p : v) CHECK(comfort_fit_inside(f, p.t / 10.0f, gr_of(p)) == (p.feel == (uint8_t)Feel::JustRight));
  }
}

static void test_thresholds() {
  // The textbook box (fewer than eight "just right"), points at 50 gr/lb: the right edge's
  // coordinate grows with temperature.
  // Plain: halfway between the warmest "just right" (70) and the first complaint (72).
  {
    std::vector<ComfortPoint> v = {te_at(1, 68, 50, Feel::JustRight), te_at(2, 69, 50, Feel::JustRight),
                                   te_at(3, 70, 50, Feel::JustRight), te_at(4, 72, 50, Feel::TooWarm),
                                   te_at(5, 73, 50, Feel::TooWarm)};
    ComfortFit f = comfort_fit(v.data(), (int)v.size(), 0);
    check_shape(f);
    CHECK(!f.tilted && f.edge[kEdgeRight].complaints == 2 && f.edge[kEdgeRight].wrong == 0);
    CHECK(comfort_fit_inside(f, 70.9f, 50) && !comfort_fit_inside(f, 71.1f, 50));
  }
  // Two places with one wrong each: between 70 and 70.5 (gap 0.5) and between 71 and 73 (gap 2).
  // The widest gap wins.
  {
    std::vector<ComfortPoint> v = {te_at(1, 68, 50, Feel::JustRight),  te_at(2, 69, 50, Feel::JustRight),
                                   te_at(3, 70, 50, Feel::JustRight),  te_at(4, 71, 50, Feel::JustRight),
                                   te_at(5, 70.5f, 50, Feel::TooWarm), te_at(6, 73, 50, Feel::TooWarm),
                                   te_at(7, 74, 50, Feel::TooWarm)};
    ComfortFit f = comfort_fit(v.data(), (int)v.size(), 0);
    check_shape(f);
    CHECK(f.edge[kEdgeRight].complaints == 3 && f.edge[kEdgeRight].wrong == 1);
    CHECK(comfort_fit_inside(f, 71.9f, 50) && !comfort_fit_inside(f, 72.1f, 50));
  }
  // Equal wrong and equal gaps: between 70 and 71, and between 72 and 73. The one nearer the "just
  // right" mean (70) wins. Two more "just right" on the Te 70 line, high and low, keep the warm
  // complaint at 71 on the right edge rather than the top (placed where the stored tenths of a
  // degree are exact, 71.0 F and 69.0 F, so the two gaps really are equal).
  {
    const float dw = 1.0f / kFitSlope;  // 22.7 gr/lb: one degree along the Te line
    std::vector<ComfortPoint> v = {te_at(1, 68, 50, Feel::JustRight), te_at(2, 70, 50, Feel::JustRight),
                                   te_at(3, 72, 50, Feel::JustRight), te_at(4, 70, 50 - dw, Feel::JustRight),
                                   te_at(5, 70, 50 + dw, Feel::JustRight), te_at(6, 71, 50, Feel::TooWarm),
                                   te_at(7, 73, 50, Feel::TooWarm)};
    ComfortFit f = comfort_fit(v.data(), (int)v.size(), 0);
    check_shape(f);
    CHECK(f.edge[kEdgeRight].complaints == 2 && f.edge[kEdgeRight].wrong == 1);
    CHECK(comfort_fit_inside(f, 70.4f, 50) && !comfort_fit_inside(f, 70.6f, 50));
  }
  // A complaint among the dots: the edge goes past every dot rather than cutting the outermost one
  // off, and never inside the median.
  {
    std::vector<ComfortPoint> v = {te_at(1, 68, 50, Feel::JustRight), te_at(2, 69, 50, Feel::JustRight),
                                   te_at(3, 70, 50, Feel::JustRight), te_at(4, 71, 50, Feel::JustRight),
                                   te_at(5, 70, 30, Feel::JustRight), te_at(6, 70, 70, Feel::JustRight),
                                   te_at(7, 69.5f, 50, Feel::TooWarm)};
    ComfortFit f = comfort_fit(v.data(), (int)v.size(), 0);
    check_shape(f);
    check_median_rule(v, 0, f);
    CHECK(f.edge[kEdgeRight].complaints == 1 && f.edge[kEdgeRight].wrong == 1);
    for (const ComfortPoint &p : v)
      if (p.feel == (uint8_t)Feel::JustRight) CHECK(comfort_fit_inside(f, p.t / 10.0f, gr_of(p)));
  }
  // The real data: every complaint went to the edge of its colour it overshoots most.
  {
    std::vector<ComfortPoint> v = parse(kReal);
    int n = (int)v.size();
    ComfortFit f = comfort_fit(v.data(), n, 0);
    float mx[4] = {-1e9f, -1e9f, -1e9f, -1e9f};
    for (const ComfortPoint &p : v)
      if (p.feel == (uint8_t)Feel::JustRight)
        for (int e = 0; e < 4; e++) mx[e] = std::fmax(mx[e], xn(f.edge[e], p));
    int to[4] = {0, 0, 0, 0};
    for (int i = 0; i < n; i++) {
      const ComfortPoint &p = v[i];
      bool warm = p.feel <= 1, cool = p.feel >= 3;
      if (!(warm || cool) || comfort_lone_warm(v.data(), n, 0, i)) continue;
      int e1 = warm ? kEdgeTop : kEdgeBottom, e2 = warm ? kEdgeRight : kEdgeLeft;
      float o1 = xn(f.edge[e1], p) - mx[e1], o2 = xn(f.edge[e2], p) - mx[e2];
      to[o1 > o2 ? e1 : e2]++;
    }
    for (int e = 0; e < 4; e++) CHECK(to[e] == f.edge[e].complaints);
  }
}

static void test_misses() {
  // A textbook box: "just right" at 68..70 F, warm complaints at 72 and 73, cool ones at 64 and 65.
  std::vector<ComfortPoint> base = {te_at(1, 68, 50, Feel::JustRight), te_at(2, 69, 50, Feel::JustRight),
                                    te_at(3, 70, 50, Feel::JustRight), te_at(4, 72, 50, Feel::TooWarm),
                                    te_at(5, 73, 50, Feel::TooWarm),   te_at(6, 65, 50, Feel::TooCool),
                                    te_at(7, 64, 50, Feel::MuchTooCold)};
  ComfortFit f = comfort_fit(base.data(), (int)base.size(), 0);
  check_shape(f);
  CHECK(f.edge[kEdgeRight].complaints == 2 && f.edge[kEdgeLeft].complaints == 2);
  CHECK(comfort_fit_misses(base.data(), (int)base.size(), 0, f) == 0);
  auto one = [&](float te, Feel feel) {
    std::vector<ComfortPoint> v = {te_at(1, te, 50, feel)};
    return comfort_fit_misses(v.data(), 1, 0, f);
  };
  CHECK(one(69, Feel::JustRight) == 0);
  CHECK(one(75, Feel::JustRight) == 1);
  CHECK(one(60, Feel::JustRight) == 1);
  CHECK(one(75, Feel::TooWarm) == 0);
  CHECK(one(69, Feel::TooWarm) == 1);      // inside
  // Straight out across the long sides from the middle (along the normal c = (0.967, 0.255)).
  auto across = [&](float k, Feel feel) {
    std::vector<ComfortPoint> v = {tw(1, 69 + 0.967f * k, 50 + 0.255f * k * kFitGrPerF, feel)};
    return comfort_fit_misses(v.data(), 1, 0, f);
  };
  CHECK(across(-3, Feel::MuchTooHot) == 1);  // past the blue left side only
  CHECK(across(-3, Feel::TooCool) == 0);
  CHECK(across(3, Feel::MuchTooCold) == 1);  // past the red right side only
  CHECK(across(3, Feel::TooWarm) == 0);
  // Far out at 50 gr/lb is past a long side and a short end of the other colour: a corner, its
  // own side, not a miss.
  CHECK(one(60, Feel::MuchTooHot) == 0);
  CHECK(one(60, Feel::TooCool) == 0);
  CHECK(one(69, Feel::TooCool) == 1);      // inside
  CHECK(one(75, Feel::MuchTooCold) == 0);
  // A lone warm answer is not a miss.
  std::vector<ComfortPoint> l = {te_at(1, 70, 50, Feel::JustRight), te_at(2, 70.5f, 50, Feel::JustRight),
                                 te_at(3, 69, 50, Feel::TooWarm)};
  CHECK(comfort_lone_warm(l.data(), 3, 0, 2));
  CHECK(comfort_fit_misses(l.data(), 3, 0, f) == 0);
  // No box, no misses.
  ComfortFit none;
  CHECK(comfort_fit_misses(base.data(), (int)base.size(), 0, none) == 0);
  CHECK(comfort_fit_misses(nullptr, 0, 0, f) == 0);
}

static void test_chips() {
  // ALL: a tilted cloud across three parts of the day. NIGHT (chip 1) has three warm complaints past
  // the lower right side and one cool one past the upper left; MORNING (chip 2) one warm complaint;
  // EVENING (chip 4) only a warm complaint and no "just right" at all.
  std::vector<ComfortPoint> v;
  line_cloud(v, 55, 12, 2, 0.15f);
  for (size_t i = 0; i < v.size(); i++) v[i].part = (uint8_t)(i % 3);
  float c = std::cos(55 / 57.29578f), s = std::sin(55 / 57.29578f);
  auto at_ac = [&](float along, float out, Feel f, int part) {  // out along +c = (sin, -cos)
    float u = 69 + along * c + out * s, w = (8 + along * s - out * c) * kFitGrPerF;
    v.push_back(tw((uint32_t)v.size() + 1, u, w, f, part));
  };
  at_ac(0.4f, 1.0f, Feel::TooWarm, 0);  // high on the cloud, so none is lone
  at_ac(0.8f, 1.2f, Feel::TooWarm, 0);
  at_ac(1.2f, 1.4f, Feel::MuchTooHot, 0);
  at_ac(0.0f, -1.2f, Feel::TooCool, 0);
  at_ac(1.0f, 1.1f, Feel::TooWarm, 1);
  at_ac(0.6f, 1.3f, Feel::TooWarm, 3);
  int n = (int)v.size();
  ComfortFit all = comfort_fit(v.data(), n, 0);
  check_shape(all);
  CHECK(all.edge[kEdgeRight].complaints == 5 && all.edge[kEdgeRight].strength == kFitStrong);
  CHECK(all.edge[kEdgeLeft].complaints == 1 && all.edge[kEdgeLeft].strength == kFitWeak);
  CHECK(!all.from_all);

  ComfortFit night = comfort_fit(v.data(), n, 1);
  check_shape(night);
  CHECK(night.au == all.au && night.av == all.av);  // the axis is always ALL's
  CHECK(night.edge[kEdgeRight].complaints == 3 && night.edge[kEdgeRight].strength == kFitStrong);
  CHECK(!night.edge[kEdgeRight].from_all);
  CHECK(night.from_all);
  for (int e : {kEdgeTop, kEdgeBottom, kEdgeLeft}) {
    CHECK(night.edge[e].from_all);
    NEAR(night.edge[e].th, all.edge[e].th, 1e-6);
    CHECK(night.edge[e].strength == (all.edge[e].strength == kFitNone ? kFitNone : kFitWeak));
  }
  CHECK(night.edge[kEdgeLeft].complaints == 1 && night.edge[kEdgeLeft].strength == kFitWeak);

  ComfortFit morning = comfort_fit(v.data(), n, 2);
  check_shape(morning);
  CHECK(morning.au == all.au && morning.av == all.av);
  for (int e = 0; e < 4; e++) {
    CHECK(morning.edge[e].from_all);
    NEAR(morning.edge[e].th, all.edge[e].th, 1e-6);
    CHECK(morning.edge[e].strength <= kFitWeak);
  }
  CHECK(morning.edge[kEdgeRight].strength == kFitWeak);

  ComfortFit evening = comfort_fit(v.data(), n, 4);
  check_shape(evening);
  CHECK(evening.have && evening.from_all && evening.just_right == 0);
  for (int e = 0; e < 4; e++) {
    CHECK(evening.edge[e].from_all);
    NEAR(evening.edge[e].th, all.edge[e].th, 1e-6);
  }
  CHECK(comfort_fit_misses(v.data(), n, 4, evening) == 0);

  // The real answers: every chip keeps ALL's axis; edges with fewer than three complaints in the
  // chip sit where ALL's do.
  std::vector<ComfortPoint> r = parse(kReal);
  int rn = (int)r.size();
  ComfortFit rall = comfort_fit(r.data(), rn, 0);
  for (int chip = 1; chip <= 4; chip++) {
    ComfortFit f = comfort_fit(r.data(), rn, chip);
    check_shape(f);
    CHECK(f.au == rall.au && f.av == rall.av);
    for (int e = 0; e < 4; e++) {
      if (f.edge[e].complaints < kFitStrongComplaints) {
        CHECK(f.edge[e].from_all);
        NEAR(f.edge[e].th, rall.edge[e].th, 1e-6);
        CHECK(f.edge[e].strength != kFitStrong);
      } else {
        CHECK(!f.edge[e].from_all);
      }
    }
    std::printf("  real chip %d: %u just right, %d misses; edges (top right bottom left):", chip, f.just_right,
                comfort_fit_misses(r.data(), rn, chip, f));
    for (int e = 0; e < 4; e++) std::printf(" %s", f.edge[e].from_all ? "ALL" : "own");
    std::printf("\n");
  }
}

static void test_degenerate() {
  // Nothing at all.
  ComfortFit f = comfort_fit(nullptr, 0, 0);
  CHECK(!f.have && finite_fit(f));
  ComfortOutline o;
  CHECK(!comfort_outline(f, o));
  CHECK(!o.top.n && !o.right.n && !o.bottom.n && !o.left.n);
  CHECK(!comfort_fit_inside(f, 70, 50));

  // Only complaints: no "just right" to measure from, so no box, in every chip.
  std::vector<ComfortPoint> c = {te_at(1, 72, 50, Feel::TooWarm), te_at(2, 73, 55, Feel::MuchTooHot),
                                 te_at(3, 66, 45, Feel::TooCool), te_at(4, 65, 40, Feel::MuchTooCold)};
  for (int chip = 0; chip <= 4; chip++) {
    f = comfort_fit(c.data(), (int)c.size(), chip);
    CHECK(!f.have && finite_fit(f));
    CHECK(!comfort_outline(f, o));
    CHECK(comfort_fit_misses(c.data(), (int)c.size(), chip, f) == 0);
  }

  // One "just right": a 1 by 1 box around it (every edge kFitNoDataMargin out).
  std::vector<ComfortPoint> one = {tw(1, 69, 48, Feel::JustRight)};
  f = comfort_fit(one.data(), 1, 0);
  check_shape(f);
  CHECK(!f.tilted);
  for (int e = 0; e < 4; e++) CHECK(f.edge[e].strength == kFitNone);
  comfort_outline(f, o);
  NEAR(std::hypot(o.top.t[1] - o.top.t[0], (o.top.g[1] - o.top.g[0]) / kFitGrPerF), 1.0, 1e-3);
  NEAR(std::hypot(o.left.t[1] - o.left.t[0], (o.left.g[1] - o.left.g[0]) / kFitGrPerF), 1.0, 1e-3);
  CHECK(comfort_fit_misses(one.data(), 1, 0, f) == 0);

  // One "just right" and complaints on every side, some right on top of it.
  std::vector<ComfortPoint> mix = {tw(1, 69, 48, Feel::JustRight), tw(2, 69, 48, Feel::TooWarm),
                                   tw(3, 72, 48, Feel::TooWarm),   tw(4, 69, 60, Feel::TooWarm),
                                   tw(5, 69, 48, Feel::TooCool),   tw(6, 66, 48, Feel::TooCool),
                                   tw(7, 69, 36, Feel::MuchTooCold)};
  f = comfort_fit(mix.data(), (int)mix.size(), 0);
  check_shape(f);
  check_median_rule(mix, 0, f);
  CHECK(comfort_fit_inside(f, mix[0].t / 10.0f, gr_of(mix[0])));

  // Ten identical "just right": no direction to read, the textbook box.
  std::vector<ComfortPoint> same;
  for (int i = 0; i < 10; i++) same.push_back(tw((uint32_t)i + 1, 69, 48, Feel::JustRight));
  same.push_back(tw(11, 69, 48, Feel::TooWarm));
  same.push_back(tw(12, 69, 48, Feel::TooCool));
  f = comfort_fit(same.data(), (int)same.size(), 0);
  check_shape(f);
  CHECK(!f.tilted);

  // Collinear "just right" (one temperature) with complaints exactly on the line as well.
  std::vector<ComfortPoint> line;
  for (int i = 0; i < 10; i++) line.push_back(tw((uint32_t)i + 1, 69.0f, 38 + 2.0f * i, Feel::JustRight));
  line.push_back(tw(11, 69.0f, 50, Feel::TooWarm));
  line.push_back(tw(12, 69.0f, 44, Feel::TooCool));
  line.push_back(tw(13, 69.0f, 70, Feel::TooWarm));
  f = comfort_fit(line.data(), (int)line.size(), 0);
  check_shape(f);
  check_median_rule(line, 0, f);

  // "Just right" only in one chip: the others borrow the whole box.
  std::vector<ComfortPoint> part = {tw(1, 69, 48, Feel::JustRight, 1), tw(2, 72, 48, Feel::TooWarm, 0),
                                    tw(3, 66, 48, Feel::TooCool, 0)};
  for (int chip = 0; chip <= 4; chip++) {
    f = comfort_fit(part.data(), 3, chip);
    check_shape(f);
  }

  // Removed answers and answers with an unknown feeling are ignored.
  std::vector<ComfortPoint> a = {te_at(1, 68, 50, Feel::JustRight), te_at(2, 70, 50, Feel::JustRight),
                                 te_at(3, 73, 50, Feel::TooWarm)};
  ComfortFit before = comfort_fit(a.data(), 3, 0);
  ComfortPoint x = te_at(4, 78, 50, Feel::JustRight);
  x.removed = true;
  a.push_back(x);
  ComfortPoint y = te_at(5, 60, 50, Feel::JustRight);
  y.feel = 9;
  a.push_back(y);
  ComfortFit after = comfort_fit(a.data(), 5, 0);
  for (int e = 0; e < 4; e++) NEAR(before.edge[e].th, after.edge[e].th, 1e-6);
  CHECK(after.just_right == 2);
}

// Review fixes (2026-12-10).

// The edge names follow the box's axes, so the colours can't swap as the tilt crosses 45 degrees:
// warm complaints beyond the warmer long side always land on the red right edge.
static void test_naming_across_45() {
  for (float deg : {35.0f, 40.0f, 44.0f, 46.0f, 50.0f, 55.0f}) {
    std::vector<ComfortPoint> v;
    line_cloud(v, deg, 12, 2, 0.15f);
    float c = std::cos(deg / 57.29578f), s = std::sin(deg / 57.29578f);
    for (int i = 0; i < 5; i++) {
      float along = -1.2f + 0.6f * i, out = 1.0f;  // +c is (sin, -cos), the whole length of the side
      v.push_back(tw((uint32_t)v.size() + 1, 69 + along * c + out * s, (8 + along * s - out * c) * kFitGrPerF,
                     Feel::TooWarm));
    }
    ComfortFit f = comfort_fit(v.data(), (int)v.size(), 0);
    check_shape(f);
    NEAR(f.angle_deg, deg, 2);
    const FitEdge &R = f.edge[kEdgeRight];
    CHECK(R.warm && R.long_side && R.nu > 0 && R.nv < 0);  // the lower right long side, red
    CHECK(f.edge[kEdgeLeft].long_side && !f.edge[kEdgeLeft].warm && f.edge[kEdgeLeft].nu < 0);
    CHECK(f.outliers == 0);
    CHECK(R.complaints == 5 && R.strength == kFitStrong);
    CHECK(comfort_fit_misses(v.data(), (int)v.size(), 0, f) == 0);
  }
}

// Warm complaints beside the dry half of a tilted cloud are real complaints: the warmer dots at the
// humid end don't make them lone. A warm answer well inside the cool side still is.
static void test_lone_band() {
  std::vector<ComfortPoint> v;
  line_cloud(v, 55, 12, 2, 0.15f);
  float c = std::cos(55 / 57.29578f), s = std::sin(55 / 57.29578f);
  auto at_ac = [&](float along, float out, Feel f) {
    v.push_back(tw((uint32_t)v.size() + 1, 69 + along * c + out * s, (8 + along * s - out * c) * kFitGrPerF, f));
  };
  for (int i = 0; i < 4; i++) at_ac(-1.6f + 0.4f * i, 0.8f, Feel::TooWarm);
  at_ac(0.0f, -1.5f, Feel::TooWarm);  // on the cool side of the dots
  int n = (int)v.size();
  for (int i = 12; i < 16; i++) CHECK(!comfort_lone_warm(v.data(), n, 0, i));
  CHECK(comfort_lone_warm(v.data(), n, 0, 16));
  ComfortFit f = comfort_fit(v.data(), n, 0);
  check_shape(f);
  CHECK(f.outliers == 1);
  CHECK(f.edge[kEdgeRight].complaints == 4 && f.edge[kEdgeRight].strength == kFitStrong);
  CHECK(comfort_fit_misses(v.data(), n, 0, f) == 0);
}

// Every "just right" of the chip is inside a chip box whose edges were borrowed, and the box is
// never thin or inside out.
static void check_chip_box(const std::vector<ComfortPoint> &v, int chip, const ComfortFit &f) {
  check_shape(f);
  CHECK(f.edge[kEdgeTop].th + f.edge[kEdgeBottom].th >= kFitMinWidth - 1e-4f);
  CHECK(f.edge[kEdgeRight].th + f.edge[kEdgeLeft].th >= kFitMinWidth - 1e-4f);
  int jr = 0, in = 0;
  for (const ComfortPoint &p : v) {
    if (!chart_point_shown(p, chip) || p.feel != (uint8_t)Feel::JustRight) continue;
    jr++;
    in += comfort_fit_inside(f, p.t / 10.0f, gr_of(p));
  }
  CHECK(jr > 0 && 2 * in >= jr);
  for (int e = 0; e < 4; e++)
    if (f.edge[e].from_all) {
      int ein = 0;
      for (const ComfortPoint &p : v)
        if (chart_point_shown(p, chip) && p.feel == (uint8_t)Feel::JustRight)
          ein += xn(f.edge[e], p) <= f.edge[e].th + 1e-4f;
      CHECK(2 * ein >= jr);
    }
}

static void test_chip_keeps_its_dots() {
  const int kMorning = 1, kEvening = 3;  // DayPart values; their chips are 2 and 4
  // A chip's own edge against ALL's opposite one: the MORNING chip's strong warm edge (five warm
  // complaints) sits below ALL's cool edge (placed by seven EVENING cool complaints).
  {
    std::vector<ComfortPoint> v = {pt(1, 66.0f, 40, Feel::JustRight, kMorning), pt(2, 66.3f, 50, Feel::JustRight, kMorning),
                                   pt(3, 66.6f, 45, Feel::JustRight, kMorning), pt(4, 68, 30, Feel::JustRight, kEvening),
                                   pt(5, 69, 40, Feel::JustRight, kEvening),    pt(6, 70, 50, Feel::JustRight, kEvening),
                                   pt(7, 71, 60, Feel::JustRight, kEvening)};
    for (int i = 0; i < 7; i++) v.push_back(pt((uint32_t)v.size() + 1, 65.9f + 0.15f * i, 45, Feel::TooCool, kEvening));
    for (int i = 0; i < 5; i++) v.push_back(pt((uint32_t)v.size() + 1, 66.1f + 0.15f * i, 45, Feel::TooWarm, kMorning));
    int n = (int)v.size();
    ComfortFit all = comfort_fit(v.data(), n, 0);
    check_shape(all);
    ComfortFit m = comfort_fit(v.data(), n, kMorning + 1);
    check_chip_box(v, kMorning + 1, m);
    CHECK(!m.edge[kEdgeRight].from_all && m.edge[kEdgeRight].strength == kFitStrong);
    CHECK(m.edge[kEdgeLeft].from_all && m.edge[kEdgeLeft].strength == kFitNone);  // moved out
    CHECK(m.edge[kEdgeRight].th + all.edge[kEdgeLeft].th < 0);  // ALL's edge would have crossed it
    for (int chip = 1; chip <= 4; chip++) {
      ComfortFit f = comfort_fit(v.data(), n, chip);
      check_shape(f);
    }
  }
  // A borrowed edge past every one of the chip's dots: MORNING's three dots lie beyond ALL's cool
  // side, which the EVENING cool complaints placed.
  {
    std::vector<ComfortPoint> v;
    for (int i = 0; i < 10; i++)
      v.push_back(tw((uint32_t)v.size() + 1, 69.5f + 0.155f * i, 38 + 2.4f * i, Feel::JustRight, kEvening));
    for (int i = 0; i < 6; i++) v.push_back(tw((uint32_t)v.size() + 1, 68.3f, 35 + 0.4f * i, Feel::TooCool, kEvening));
    for (int i = 0; i < 3; i++) v.push_back(tw((uint32_t)v.size() + 1, 67.4f, 28 + 0.5f * i, Feel::JustRight, kMorning));
    for (int i = 0; i < 3; i++) v.push_back(tw((uint32_t)v.size() + 1, 67.85f, 31 + 0.5f * i, Feel::TooWarm, kMorning));
    int n = (int)v.size();
    ComfortFit all = comfort_fit(v.data(), n, 0);
    check_shape(all);
    ComfortFit m = comfort_fit(v.data(), n, kMorning + 1);
    check_chip_box(v, kMorning + 1, m);
    int in = 0;
    for (const ComfortPoint &p : v)
      if (p.part == kMorning && p.feel == (uint8_t)Feel::JustRight) in += comfort_fit_inside(m, p.t / 10.0f, gr_of(p));
    CHECK(in == 3);
    print_fit("chip past an ALL edge, MORNING", m);
  }
}

int main() {
  test_te();
  test_real_answers();
  test_textbook_fallback();
  test_tilt_clamp();
  test_lone_warm();
  test_one_sided_and_strength();
  test_thresholds();
  test_misses();
  test_chips();
  test_degenerate();
  test_naming_across_45();
  test_lone_band();
  test_chip_keeps_its_dots();
  std::printf("comfort_fit tests: %d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
