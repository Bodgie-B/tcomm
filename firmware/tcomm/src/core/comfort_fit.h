// The comfort chart's outline (Mike, 2026-12-10): a dashed outline predicting the edges of the
// tenant's comfort, refitted from the survey's answers every time the chart opens, so each new
// answer moves it. Top and right edges are drawn red, left and bottom blue. Later the same fit may
// drive automatic "too warm / too cool" phone notices; nothing does yet.
//
// Plain C++ (no LVGL), tested on the PC (tests/test_comfort_fit.cpp).
//
// Version 2 (Mike, 2026-12-10): the answers choose the tilt. Mike drew his own outline on the real
// chart: a rotated box lying along the diagonal of the "just right" dots. So the outline is a box
// whose long axis follows those dots, within limits:
//
// - The fit works in u = T (F) and v = W / kFitGrPerF (W in gr/lb), so a degree and 6 gr/lb weigh
//   the same.
// - Lone warm answers: a "too warm" or "much too hot" answer with at least kFitLoneJustRight "just
//   right" answers kFitLoneMargin or more warmer than it (on the effective temperature
//   Te = T + kFitSlope * (W - 50)) is an outlier. Only "just right" answers near it along the long
//   axis count (within kFitLoneBand): a tilted cloud's humid end is warmer in Te than its dry end,
//   so comparing with every dot set aside real complaints beside the dry end (review, 2026-12-10).
//   An outlier is left out of the fit, still drawn as an ordinary dot, and counted in
//   ComfortFit::outliers. Only warm answers get this rule.
// - The long axis is the principal axis of the "just right" answers of the ALL set (every chip uses
//   it) when there are at least kFitTiltMinJr of them and their cloud is at least kFitTiltMinElong
//   times longer than wide, clamped to kFitTiltMinDeg..kFitTiltMaxDeg from the u axis (up and to
//   the right only). Otherwise the textbook box: the long axis along a line of constant Te, which
//   gives v1's slanted sides.
// - The box has four edges, two across the long axis (its ends) and two along it (its sides),
//   named by the box's own axes at every tilt: top = the upper end, right = the warmer long side,
//   bottom = the lower end, left = the cooler long side. So the red edges are the upper end and the
//   warm side, where the warm complaints lie. (The first naming, by whichever normal pointed most
//   up, swapped the long sides' colours when the tilt crossed 45 degrees; review, 2026-12-10.)
// - Each warm complaint (outliers aside) belongs to one red edge and each cool complaint to one
//   blue edge: the one it lies furthest outside of, measured from the "just right" answers' extent
//   along that edge's normal (ties go to the long side).
// - Each edge is a threshold along its normal chosen like v1: the midpoint between neighbouring
//   values (the "just right" answers and the edge's complaints) that gets the fewest answers wrong;
//   ties go to the widest gap, then nearest the "just right" mean. One more place is tried: past
//   every value by kFitNoDataMargin (counted as no gap), so an edge whose complaints all lie among
//   the dots needn't cut off the outermost one. It never cuts inside the "just
//   right" median, so at least half of them are always inside. An edge without complaints sits
//   kFitNoDataMargin beyond the "just right" extent and has no strength.
// - A chip's edge borrowed from ALL (see comfort_fit) never cuts inside the chip's own "just right"
//   median and never leaves the box thinner than kFitMinWidth; if it would, it moves out to
//   kFitNoDataMargin past the chip's dots, with no strength (review, 2026-12-10).
#pragma once
#include "comfort_chart.h"

namespace tc {

constexpr float kFitSlope = 0.044f;        // F per gr/lb: the slant of ASHRAE 55's winter edges
constexpr float kFitGrPerF = 6.0f;         // gr/lb that weigh as much as one degree in the fit
constexpr int kFitLoneJustRight = 2;       // warmer "just right" answers that make a warm one lone
constexpr float kFitLoneMargin = 0.75f;    // how much warmer they must be, effective F
constexpr float kFitLoneBand = 1.0f;       // only those this near it along the long axis (u units)
constexpr int kFitTiltMinJr = 8;           // "just right" answers before they may tilt the box
constexpr float kFitTiltMinElong = 2.0f;   // their cloud's long/short spread (eigenvalue) ratio
constexpr float kFitTiltMinDeg = 20.0f;    // the long axis's angle from the u axis: no flatter
constexpr float kFitTiltMaxDeg = 80.0f;    // and no steeper
constexpr float kFitNoDataMargin = 0.5f;   // an edge without complaints: this far past the dots (u units)
constexpr int kFitStrongComplaints = 3;    // complaints on an edge before it counts as strong
constexpr float kFitMinWidth = 0.25f;      // a chip's box with a borrowed edge: at least this wide (u units)

// How sure an edge is.
enum FitStrength : uint8_t { kFitNone = 0, kFitWeak = 1, kFitStrong = 2 };

// The edges by their names on screen.
enum FitEdgeId : uint8_t { kEdgeTop = 0, kEdgeRight = 1, kEdgeBottom = 2, kEdgeLeft = 3 };

// One edge of the box: a line in (u, v). A point is inside it when dot(p, normal) <= th.
struct FitEdge {
  float nu = 0, nv = 0;        // the outward normal, a unit vector in (u, v)
  float th = 0;                // the threshold along the normal
  bool long_side = false;      // runs along the long axis (right and left)
  bool warm = false;           // red (top and right); else blue
  uint8_t strength = kFitNone;
  uint16_t complaints = 0;     // complaints assigned to it among the answers used
  uint16_t wrong = 0;          // of the "just right" answers and its complaints, on the wrong side
  bool from_all = false;       // a chip's edge that took the ALL fit's position
};

struct ComfortFit {
  bool have = false;           // a box was fitted (needs at least one "just right" answer)
  bool tilted = false;         // the long axis came from the answers; else the textbook box
  float au = 0, av = 1;        // the long axis, a unit vector in (u, v) pointing up
  float angle_deg = 90;        // its angle from the u axis
  FitEdge edge[4];             // by FitEdgeId
  uint16_t just_right = 0;     // "just right" answers used
  uint16_t outliers = 0;       // lone warm answers left out of the fit
  bool from_all = false;       // a chip's fit with at least one edge from the ALL fit
};

// A point's effective temperature.
float comfort_te(float t_f, float gr_per_lb);

// Whether pts[i] is a lone warm answer among the answers shown with this chip (false when pts[i]
// isn't shown or isn't a warm answer).
bool comfort_lone_warm(const ComfortPoint *pts, int n, int chip, int i);

// The fit for the answers chart_point_shown(p, chip) lets through (0 = ALL, else a DayPart + 1).
// The long axis always comes from ALL. For a chip, an edge with fewer than kFitStrongComplaints
// complaints in that chip takes the ALL fit's position, weak (none if the ALL edge has none), unless
// that would cut into the chip's own dots (then kFitNoDataMargin past them, none).
ComfortFit comfort_fit(const ComfortPoint *pts, int n, int chip);

// Whether a chart point (T in F, W in gr/lb) is inside the fitted box.
bool comfort_fit_inside(const ComfortFit &fit, float t_f, float gr_per_lb);

// How many of the answers shown with this chip the box gets wrong: a "just right" outside it, a
// warm complaint inside it or past a blue edge, a cool complaint inside it or past a red edge. A
// complaint past edges of both colours (beyond a corner) is on its own side, not wrong: in a
// slanted box a "too warm" far to the right also crosses the short blue end. Lone warm answers are
// not counted (see ComfortFit::outliers). No box, no misses.
int comfort_fit_misses(const ComfortPoint *pts, int n, int chip, const ComfortFit &fit);

// ---- the outline ----------------------------------------------------------------------------
constexpr int kOutlineMaxPts = 2;  // every edge is one straight line

// One edge as a polyline in the chart's own units: temperature (F) and moisture (gr/lb).
struct OutlineEdge {
  uint8_t n = 0;                 // points; 0 when the edge isn't drawn
  uint8_t strength = kFitNone;
  float t[kOutlineMaxPts] = {};
  float g[kOutlineMaxPts] = {};
};

// The four edges, each from one corner of the box to the next. top and bottom run left to right,
// left and right run bottom to top.
struct ComfortOutline {
  OutlineEdge top, right, bottom, left;
};

// Builds the four edges for a fit. False (and nothing drawn) when there is no box.
bool comfort_outline(const ComfortFit &fit, ComfortOutline &out);

}  // namespace tc
