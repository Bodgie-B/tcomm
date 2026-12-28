// The comfort chart's outline: fitting the box to the answers and building its edges. See
// comfort_fit.h.
#include "comfort_fit.h"
#include <algorithm>
#include <math.h>
#include <stdlib.h>

namespace tc {

namespace {

constexpr float kSame = 1e-4f;    // values closer than this are one value
constexpr float kEdgeEps = 1e-4f; // a point this close to an edge is on it (inside)
constexpr float kGapSame = 0.01f;  // gaps this close are a tie (the answers are stored in tenths)

enum Kind : uint8_t { kJr = 0, kWarm = 1, kCool = 2 };

// An answer as the fit sees it.
struct P {
  float u, v, te;
  uint8_t kind;
  bool lone;  // a lone warm answer: left out of the fit
};

// The answers shown with this chip, into out (room for n). Returns how many.
int collect(const ComfortPoint *pts, int n, int chip, P *out) {
  int m = 0;
  for (int i = 0; pts && i < n; i++) {
    const ComfortPoint &p = pts[i];
    if (!chart_point_shown(p, chip)) continue;
    uint8_t k;
    if (p.feel == (uint8_t)Feel::JustRight) k = kJr;
    else if (p.feel == (uint8_t)Feel::TooWarm || p.feel == (uint8_t)Feel::MuchTooHot) k = kWarm;
    else if (p.feel == (uint8_t)Feel::TooCool || p.feel == (uint8_t)Feel::MuchTooCold) k = kCool;
    else continue;
    float t = p.t / 10.0f, g = grains_per_lb(t, p.h / 10.0f);
    if (!isfinite(t) || !isfinite(g)) continue;
    out[m++] = P{t, g / kFitGrPerF, comfort_te(t, g), k, false};
  }
  return m;
}

struct Axis {
  float au, av, deg;
  bool tilted;
};

// Whether warm answer w is lone among the m answers p: at least kFitLoneJustRight "just right"
// answers near it along the long axis (within kFitLoneBand) have Te >= its Te + kFitLoneMargin.
bool is_lone(const P &w, const P *p, int m, const Axis &ax) {
  if (w.kind != kWarm) return false;
  float wa = w.u * ax.au + w.v * ax.av;
  int warmer = 0;
  for (int i = 0; i < m; i++)
    if (p[i].kind == kJr && fabsf(p[i].u * ax.au + p[i].v * ax.av - wa) <= kFitLoneBand &&
        p[i].te >= w.te + kFitLoneMargin)
      warmer++;
  return warmer >= kFitLoneJustRight;
}

// Marks the lone warm answers; returns how many.
int mark_lone(P *p, int m, const Axis &ax) {
  int lone = 0;
  for (int i = 0; i < m; i++) {
    p[i].lone = is_lone(p[i], p, m, ax);
    if (p[i].lone) lone++;
  }
  return lone;
}

Axis axis_from(float x, float y, bool tilted) {
  float len = sqrtf(x * x + y * y);
  Axis a;
  a.au = x / len;
  a.av = y / len;
  a.deg = atan2f(a.av, a.au) * 57.29578f;
  a.tilted = tilted;
  return a;
}

// The textbook box's long axis: along a line of constant Te, dT/dW = -kFitSlope.
Axis textbook_axis() { return axis_from(-kFitSlope * kFitGrPerF, 1.0f, false); }

// The long axis from the "just right" answers' principal axis, or the textbook one.
Axis axis_of(const P *p, int m) {
  int k = 0;
  double su = 0, sv = 0;
  for (int i = 0; i < m; i++)
    if (p[i].kind == kJr) {
      su += p[i].u;
      sv += p[i].v;
      k++;
    }
  if (k < kFitTiltMinJr) return textbook_axis();
  double mu = su / k, mv = sv / k, a = 0, b = 0, d = 0;
  for (int i = 0; i < m; i++)
    if (p[i].kind == kJr) {
      double du = p[i].u - mu, dv = p[i].v - mv;
      a += du * du;
      b += du * dv;
      d += dv * dv;
    }
  a /= k;
  b /= k;
  d /= k;
  double half = (a + d) / 2, r = sqrt((a - d) * (a - d) / 4 + b * b);
  double l1 = half + r, l2 = half - r;
  if (!(l1 > 1e-9)) return textbook_axis();          // every dot in one place
  if (l2 > 1e-12 * l1 && l1 / l2 < kFitTiltMinElong) return textbook_axis();  // a round cloud
  double x, y;
  if (fabs(b) > 1e-12) {
    double x1 = l1 - d, y1 = b, x2 = b, y2 = l1 - a;  // two forms of the same eigenvector
    if (x1 * x1 + y1 * y1 >= x2 * x2 + y2 * y2) x = x1, y = y1;
    else x = x2, y = y2;
  } else if (a >= d) x = 1, y = 0;
  else x = 0, y = 1;
  if (y < 0 || (y == 0 && x < 0)) x = -x, y = -y;
  double deg = atan2(y, x) * 57.29577951308232;  // 0..180
  // Up and to the right only: an axis outside 20..80 goes to the nearer limit (angles of a line
  // repeat every 180 degrees, so 140 is halfway between 80 and 20 + 180).
  if (deg < kFitTiltMinDeg || deg > 140.0) deg = kFitTiltMinDeg;
  else if (deg > kFitTiltMaxDeg) deg = kFitTiltMaxDeg;
  double rad = deg / 57.29577951308232;
  return axis_from((float)cos(rad), (float)sin(rad), true);
}

float dotn(const P &p, const FitEdge &e) { return p.u * e.nu + p.v * e.nv; }

// The four edges' normals and names for this axis. a = the long axis, c = a turned toward +u.
// The names follow the box's own axes, whatever its tilt: top = the upper end (normal +a), right =
// the warmer long side (+c), bottom = the lower end (-a), left = the cooler long side (-c). Naming
// by whichever normal points most up made the long sides swap colours when the tilt crossed 45
// degrees (review, 2026-12-10). The warm complaints lie beyond +c, so +c has to be red.
void name_edges(const Axis &ax, ComfortFit &f) {
  float cu = ax.av, cv = -ax.au;
  float names[4][2] = {{ax.au, ax.av}, {cu, cv}, {-ax.au, -ax.av}, {-cu, -cv}};  // top, right, bottom, left
  for (int e = 0; e < 4; e++) {
    FitEdge &g = f.edge[e];
    g = FitEdge{};
    g.nu = names[e][0];
    g.nv = names[e][1];
    g.long_side = e == kEdgeRight || e == kEdgeLeft;
    g.warm = e == kEdgeTop || e == kEdgeRight;
  }
}

struct Item {
  float x;
  bool complaint;  // else "just right"
};

// How many are wrong at this threshold: "just right" beyond it, complaints inside it.
int wrong_at(const Item *it, int k, float th) {
  int w = 0;
  for (int i = 0; i < k; i++) {
    if (it[i].complaint) w += it[i].x < th;
    else w += it[i].x > th;
  }
  return w;
}

// One edge's threshold from its items (the "just right" answers and its complaints). jr_max is
// the "just right" extent along its normal.
void fit_edge(FitEdge &e, Item *it, int k, int jr, int comp, float jr_max) {
  e.complaints = (uint16_t)comp;
  if (comp == 0) {
    e.th = jr_max + kFitNoDataMargin;
    e.strength = kFitNone;
    e.wrong = 0;
    return;
  }
  std::sort(it, it + k, [](const Item &x, const Item &y) { return x.x < y.x; });
  // The "just right" mean and median along the normal.
  double sum = 0;
  float lo_mid = 0, hi_mid = 0;
  for (int i = 0, j = 0; i < k; i++) {
    if (it[i].complaint) continue;
    sum += it[i].x;
    if (j == (jr - 1) / 2) lo_mid = it[i].x;
    if (j == jr / 2) hi_mid = it[i].x;
    j++;
  }
  float mean = (float)(sum / jr), med = (lo_mid + hi_mid) / 2;
  int comp_below = 0, jr_below = 0;  // among it[0..i]
  float best_gap = 0, best_th = med;
  int best_err = -1;
  for (int i = 0; i + 1 < k; i++) {
    if (it[i].complaint) comp_below++;
    else jr_below++;
    if (it[i + 1].x - it[i].x <= kSame) continue;  // not between two distinct values
    float th = (it[i].x + it[i + 1].x) / 2, gap = it[i + 1].x - it[i].x;
    if (th < med) continue;  // would cut inside the "just right" median
    int err = comp_below + (jr - jr_below);
    bool better = best_err < 0 || err < best_err;
    if (!better && err == best_err) {
      if (gap > best_gap + kGapSame) better = true;
      else if (gap > best_gap - kGapSame && fabsf(th - mean) < fabsf(best_th - mean)) better = true;
    }
    if (better) {
      best_err = err;
      best_gap = gap;
      best_th = th;
    }
  }
  // One more candidate past every value, where an edge without complaints sits. Without it an edge
  // whose complaints all lie among the dots would have to cut off its outermost dot. Its gap counts
  // as nothing, so a midpoint as good wins.
  {
    float th = it[k - 1].x + kFitNoDataMargin;
    int err = wrong_at(it, k, th);
    if (best_err < 0 || err < best_err) {
      best_err = err;
      best_th = th;
    }
  }
  e.th = best_th;
  e.wrong = (uint16_t)best_err;
  e.strength = comp >= kFitStrongComplaints ? kFitStrong : kFitWeak;
}

// The box for one set of answers (lone ones already marked) with a given axis.
ComfortFit fit_set(P *p, int m, const Axis &ax, int lone) {
  ComfortFit f;
  f.tilted = ax.tilted;
  f.au = ax.au;
  f.av = ax.av;
  f.angle_deg = ax.deg;
  f.outliers = (uint16_t)lone;
  name_edges(ax, f);
  int jr = 0;
  for (int i = 0; i < m; i++) jr += p[i].kind == kJr;
  f.just_right = (uint16_t)jr;
  if (jr == 0) return f;  // nothing to measure the edges from

  // The "just right" extent along each edge's normal.
  float jr_max[4];
  for (int e = 0; e < 4; e++) {
    jr_max[e] = -1e30f;
    for (int i = 0; i < m; i++)
      if (p[i].kind == kJr) jr_max[e] = std::max(jr_max[e], dotn(p[i], f.edge[e]));
  }
  // Each complaint to one edge of its colour: the one it overshoots most (ties: the long side).
  int8_t *to = (int8_t *)malloc((size_t)(m > 0 ? m : 1));
  Item *it = (Item *)malloc((size_t)(m > 0 ? m : 1) * sizeof(Item));
  if (!to || !it) {
    free(to);
    free(it);
    return f;
  }
  for (int i = 0; i < m; i++) {
    to[i] = -1;
    if (p[i].kind == kJr || p[i].lone) continue;
    bool warm = p[i].kind == kWarm;
    int e1 = warm ? kEdgeTop : kEdgeBottom, e2 = warm ? kEdgeRight : kEdgeLeft;
    float o1 = dotn(p[i], f.edge[e1]) - jr_max[e1], o2 = dotn(p[i], f.edge[e2]) - jr_max[e2];
    if (fabsf(o1 - o2) <= 1e-6f) to[i] = (int8_t)(f.edge[e1].long_side ? e1 : e2);
    else to[i] = (int8_t)(o1 > o2 ? e1 : e2);
  }
  for (int e = 0; e < 4; e++) {
    int k = 0, comp = 0;
    for (int i = 0; i < m; i++) {
      if (p[i].kind == kJr) it[k++] = Item{dotn(p[i], f.edge[e]), false};
      else if (to[i] == e) {
        it[k++] = Item{dotn(p[i], f.edge[e]), true};
        comp++;
      }
    }
    fit_edge(f.edge[e], it, k, jr, comp, jr_max[e]);
  }
  free(to);
  free(it);
  f.have = true;
  return f;
}

// An edge borrowed from the ALL fit: its position, at most weak.
void borrow(FitEdge &e, const FitEdge &all) {
  uint16_t comp = e.complaints;
  e = all;
  e.complaints = comp;
  e.wrong = 0;
  if (e.strength > kFitWeak) e.strength = kFitWeak;
  e.from_all = true;
}

// The "just right" answers' median and extent along an edge's normal. False when there are none.
bool jr_spread(const P *p, int m, const FitEdge &e, float &med, float &mx) {
  float *x = (float *)malloc((size_t)(m > 0 ? m : 1) * sizeof(float));
  if (!x) return false;
  int k = 0;
  for (int i = 0; i < m; i++)
    if (p[i].kind == kJr) x[k++] = dotn(p[i], e);
  if (k > 0) {
    std::sort(x, x + k);
    med = (x[(k - 1) / 2] + x[k / 2]) / 2;
    mx = x[k - 1];
  }
  free(x);
  return k > 0;
}

// A borrowed edge moved out to the chip's own dots: kFitNoDataMargin past them, no strength.
void push_out(FitEdge &e, float mx) {
  e.th = mx + kFitNoDataMargin;
  e.strength = kFitNone;
}

// A chip's borrowed edges must keep the chip's own dots (review, 2026-12-10): ALL's edge may cut
// up to ALL's median, which can be past every one of the chip's dots, or past the chip's own
// opposite edge, turning the box inside out. A borrowed edge that cuts inside the chip's "just
// right" median, or leaves the box thinner than kFitMinWidth across, moves out to the chip's dots.
void keep_chip_dots(ComfortFit &c, const P *p, int m) {
  float med[4], mx[4];
  for (int e = 0; e < 4; e++)
    if (!jr_spread(p, m, c.edge[e], med[e], mx[e])) return;
  for (int e = 0; e < 4; e++)
    if (c.edge[e].from_all && c.edge[e].th < med[e] - kEdgeEps) push_out(c.edge[e], mx[e]);
  for (int e = 0; e < 2; e++) {
    FitEdge &x = c.edge[e], &y = c.edge[e + 2];  // top and bottom, right and left
    if (x.th + y.th >= kFitMinWidth) continue;
    if (x.from_all) push_out(x, mx[e]);
    if (y.from_all) push_out(y, mx[e + 2]);
  }
}

}  // namespace

float comfort_te(float t_f, float gr_per_lb) { return t_f + kFitSlope * (gr_per_lb - 50.0f); }

bool comfort_lone_warm(const ComfortPoint *pts, int n, int chip, int i) {
  if (!pts || i < 0 || i >= n || !chart_point_shown(pts[i], chip)) return false;
  if (pts[i].feel != (uint8_t)Feel::TooWarm && pts[i].feel != (uint8_t)Feel::MuchTooHot) return false;
  P *buf = (P *)malloc((size_t)n * sizeof(P));
  if (!buf) return false;
  Axis ax = axis_of(buf, collect(pts, n, 0, buf));  // the axis is always ALL's
  int m = collect(pts, n, chip, buf);
  P w;
  bool lone = collect(pts + i, 1, chip, &w) == 1 && is_lone(w, buf, m, ax);
  free(buf);
  return lone;
}

ComfortFit comfort_fit(const ComfortPoint *pts, int n, int chip) {
  ComfortFit none;
  if (!pts || n <= 0) {
    name_edges(textbook_axis(), none);
    return none;
  }
  P *buf = (P *)malloc((size_t)n * sizeof(P));
  if (!buf) return none;
  int m = collect(pts, n, 0, buf);
  Axis ax = axis_of(buf, m);
  int lone = mark_lone(buf, m, ax);
  ComfortFit all = fit_set(buf, m, ax, lone);
  if (chip == 0) {
    free(buf);
    return all;
  }
  m = collect(pts, n, chip, buf);
  lone = mark_lone(buf, m, ax);
  ComfortFit c = fit_set(buf, m, ax, lone);
  if (!all.have || !c.have) free(buf);
  if (!all.have) return c;  // no "just right" anywhere, so none in the chip either
  if (!c.have) {
    // No "just right" in the chip: the whole box is the ALL box.
    for (int e = 0; e < 4; e++) borrow(c.edge[e], all.edge[e]);
    c.have = true;
    c.from_all = true;
    return c;
  }
  for (int e = 0; e < 4; e++)
    if (c.edge[e].complaints < kFitStrongComplaints) {
      borrow(c.edge[e], all.edge[e]);
      c.from_all = true;
    }
  keep_chip_dots(c, buf, m);
  free(buf);
  return c;
}

bool comfort_fit_inside(const ComfortFit &fit, float t_f, float gr_per_lb) {
  if (!fit.have) return false;
  P p{t_f, gr_per_lb / kFitGrPerF, 0, kJr, false};
  for (int e = 0; e < 4; e++)
    if (dotn(p, fit.edge[e]) > fit.edge[e].th + kEdgeEps) return false;
  return true;
}

int comfort_fit_misses(const ComfortPoint *pts, int n, int chip, const ComfortFit &fit) {
  if (!fit.have || !pts || n <= 0) return 0;
  P *buf = (P *)malloc((size_t)n * sizeof(P));
  if (!buf) return 0;
  int m = collect(pts, n, chip, buf);
  mark_lone(buf, m, Axis{fit.au, fit.av, fit.angle_deg, fit.tilted});
  int miss = 0;
  for (int i = 0; i < m; i++) {
    const P &p = buf[i];
    if (p.lone) continue;  // counted in ComfortFit::outliers instead
    bool past[4], inside = true;
    for (int e = 0; e < 4; e++) {
      past[e] = dotn(p, fit.edge[e]) > fit.edge[e].th + kEdgeEps;
      if (past[e]) inside = false;
    }
    bool past_red = past[kEdgeTop] || past[kEdgeRight], past_blue = past[kEdgeBottom] || past[kEdgeLeft];
    // Past an edge of its own colour as well (a corner of the box) is on its own side: not a miss.
    if (p.kind == kJr) miss += !inside;
    else if (p.kind == kWarm) miss += inside || (past_blue && !past_red);
    else miss += inside || (past_red && !past_blue);
  }
  free(buf);
  return miss;
}

namespace {

// Where two neighbouring edges meet, in chart units. Their normals are at right angles, so the
// corner is th1 * n1 + th2 * n2.
void corner(const FitEdge &a, const FitEdge &b, float &t, float &g) {
  t = a.th * a.nu + b.th * b.nu;
  g = (a.th * a.nv + b.th * b.nv) * kFitGrPerF;
}

// One edge between two corners; by_t orders the two points left to right, else bottom to top.
void edge_line(const FitEdge &e, const FitEdge &before, const FitEdge &after, bool by_t, OutlineEdge &out) {
  float t0, g0, t1, g1;
  corner(before, e, t0, g0);
  corner(e, after, t1, g1);
  bool swap = by_t ? (t1 < t0 || (t1 == t0 && g1 < g0)) : (g1 < g0 || (g1 == g0 && t1 < t0));
  if (swap) {
    std::swap(t0, t1);
    std::swap(g0, g1);
  }
  out.n = 2;
  out.strength = e.strength;
  out.t[0] = t0;
  out.g[0] = g0;
  out.t[1] = t1;
  out.g[1] = g1;
}

}  // namespace

bool comfort_outline(const ComfortFit &fit, ComfortOutline &out) {
  out = ComfortOutline{};
  if (!fit.have) return false;
  const FitEdge *e = fit.edge;
  edge_line(e[kEdgeTop], e[kEdgeLeft], e[kEdgeRight], true, out.top);
  edge_line(e[kEdgeRight], e[kEdgeTop], e[kEdgeBottom], false, out.right);
  edge_line(e[kEdgeBottom], e[kEdgeRight], e[kEdgeLeft], true, out.bottom);
  edge_line(e[kEdgeLeft], e[kEdgeBottom], e[kEdgeTop], false, out.left);
  return true;
}

}  // namespace tc
