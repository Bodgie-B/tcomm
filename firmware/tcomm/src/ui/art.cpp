// The Arduino build uses -Os; the artwork is drawn pixel by pixel on every redraw.
#pragma GCC optimize("O2")
#include "art.h"
#include <math.h>
#include "board_art.h"
#include "theme.h"

namespace art {

using boardart::Paint;
using gfx::Canvas;
using gfx::Color;
using gfx::hex;
using gfx::RRect;

static constexpr float kPi = 3.14159265f;

// ---------------------------------------------------------------------------------------------
// Sky (spec section 5): bands, rings around the sun or moon, the disc and two hills. The faint
// rings the boards lay over everything, tiles and text included, are LVGL objects on top of the
// main screen (ui.cpp), so no tile has to be redrawn as the sun moves.

void sky(Canvas &c, tc::Phase ph, float p, bool moon) {
  const boardart::SkyPhase &s = boardart::kSky[(int)ph];
  c.clear(hex(s.bands[0]));
  c.fill_rect(0, 190, kScreenW, kScreenH, hex(s.bands[1]));
  c.fill_rect(0, 290, kScreenW, kScreenH, hex(s.bands[2]));
  c.fill_rect(0, 380, kScreenW, kScreenH, hex(s.bands[3]));
  if (moon)
    for (const auto &st : boardart::kSkyStars) c.fill_circle(st[0], st[1], st[2], hex(0xCDBFA0));
  float x = 20 + p * 760, y = 360 - 300 * sinf(kPi * p);
  for (int i = 0; i < 4; i++) c.fill_circle(x, y, s.ring_r[i], hex(s.ring_c[i]));
  for (int i = 0; i < boardart::kSkyHills.n; i++)
    boardart::draw_shape(c, boardart::kSkyHills.shapes[i], hex(s.hills[i]));
}

// ---------------------------------------------------------------------------------------------
// Date strip (spec section 4e): a disc on its arc, hills, a tower and pines in a region at the
// right end (118 px with the dog out, 299 with it in), or with a holiday message only the disc
// and a holly sprig, in the 49 px before the message. All of it at 90 percent.

// The fire tower on the strip (Mike, 2026-10-26): legs a pixel thinner than the board's and nearly
// upright, braced, with a catwalk and a band of windows round the cab, so it reads as a fire
// lookout. The board's own legs (shape kTowerLegs of kStripIn and kStripOut) are left out; cx is the
// tower's centre (the cab's), col the tower's colour, sky the strip's.
constexpr int kTowerLegs = 2;
static void fire_tower(Canvas &c, float cx, Color col, Color sky) {
  const float top = 15.5f, foot = 26.0f, w = 1.25f, half_top = 3.4f, half_foot = 4.2f;
  auto half = [&](float y) { return half_top + (half_foot - half_top) * (y - top) / (foot - top); };
  c.line(cx - half_top, top, cx - half_foot, foot, w, col);
  c.line(cx + half_top, top, cx + half_foot, foot, w, col);
  const float ys[3] = {top + 0.6f, (top + foot) / 2, foot - 0.6f};  // two X braces, thin
  for (int i = 0; i < 2; i++) {
    c.line(cx - half(ys[i]), ys[i], cx + half(ys[i + 1]), ys[i + 1], 0.7f, col);
    c.line(cx + half(ys[i]), ys[i], cx - half(ys[i + 1]), ys[i + 1], 0.7f, col);
  }
  c.line(cx - 5.5f, 15.3f, cx + 5.5f, 15.3f, 0.9f, col);  // the catwalk
  c.fill_rect(cx - 3.2f, 11.4f, cx + 3.2f, 13.0f, sky);    // the windows
}

void strip(Canvas &c, tc::Phase ph, float p, bool moon, bool dog_out, float holiday_x, tc::DayIcon icon) {
  Color base = theme::sky(ph).strip;
  float w = (float)c.width(), h = (float)c.height();
  c.clear(base, 0);
  RRect rr{0, 0, w, h, h / 2, h / 2, h / 2, h / 2};
  c.fill_rrect(rr, base);
  c.set_clip(&rr);
  bool holiday = holiday_x > 0;
  float W = holiday ? 49.0f : (float)(dog_out ? kStripSceneryOut : kStripSceneryIn);
  float left = holiday ? holiday_x - 55.3f : w - W;  // the board's region ends 6 px before the message
  if (holiday) {
    // The day's icon where the boards had their holly, without the sun or moon (they'd overlap).
    day_icon(c, icon, left + 4, 6, 44);
  } else if (moon) {
    // A crescent: the moon, then a disc of the strip's colour over it, 5 right and 3 up.
    float k = W / 299.0f;  // placed on the Night board's 299 px region; stretched to this one
    const float(*m)[4] = boardart::kCrescent;
    c.fill_circle(left + m[0][0] * k, m[0][1], m[0][2], hex(boardart::kCrescentColour));
    c.fill_circle(left + m[0][0] * k + (m[1][0] - m[0][0]), m[1][1], m[1][2], base);
    if (!holiday)
      for (const auto &st : boardart::kStripStars) c.fill_circle(left + st[0] * W, st[1], st[2], hex(boardart::kCrescentColour));
  } else {
    c.fill_circle(left + 14 + p * (W - 28), 42 - 34 * sinf(kPi * p), boardart::kStripDiscR,
                  hex(boardart::kStripDisc[(int)ph]));
  }
  Paint pt{};
  pt.strip = base;
  if (!holiday) {
    const boardart::Group &g = dog_out ? boardart::kStripOut : boardart::kStripIn;
    c.set_clip(&rr);
    for (int i = 0; i < g.n; i++)
      if (i != kTowerLegs) boardart::draw_shape(c, g.shapes[i], boardart::colour(g.shapes[i], pt), left, 0);
    fire_tower(c, left + (dog_out ? 85.0f : 215.0f), boardart::colour(g.shapes[kTowerLegs], pt), base);
  }
  c.set_clip(nullptr);
  c.multiply_alpha(0.9f);
}

// ---------------------------------------------------------------------------------------------
// Tiles

void floor_tile(Canvas &c, tc::Floor f, int st, tc::Mode m) {
  theme::StatusColors sc = theme::status_colors(st, m);
  RRect tile{0, 0, (float)kFloorW, (float)kFloorH, 60, 24, 60, 24};
  // The status zone (M0 0H362A24 24 0 0 1 386 24V133A60 60 0 0 1 326 193H0Z) inside the tile.
  RRect zone{0, 0, (float)kStatusW, (float)kFloorH, 60, 24, 60, 24};
  c.clear(sc.tint, 0);
  Paint pt{};
  pt.zone_w = sc.tint;
  pt.zone_s = sc.tile;
  pt.mode = (int)m;
  // BUSY is the one light tile (dark text): its scenery lightens where the others' darkens.
  pt.cls = m == tc::Mode::Night ? boardart::kNight : (st == (int)tc::Status::Busy ? boardart::kLight : boardart::kDark);
  boardart::draw(c, f == tc::Floor::Upstairs ? boardart::kUpTile : boardart::kDownTile, pt, 0, 0, &tile, &zone);
  c.multiply_alpha(0.9f);
}

// Mike's colours for the Outside tile (2026-10-31): a little light green in the trees and their
// reflections, which the boards have in taupe, and a very little light blue in the lake and its
// ripples. Found by the boards' own day colour, so a regenerated board_art_data.h keeps the
// change. Day, evening, night.
struct Recolour {
  uint32_t board, rgb[3];
};
static const Recolour kOutsideRecolour[] = {
    {0xA89C84, {0x9CA886, 0x8B9675, 0x324540}},  // the trees
    {0xBBAE93, {0xB3BD9E, 0x9FA888, 0x35473F}},  // their reflections in the lake
    {0xF2E7D2, {0xE6ECE6, 0xD5D9CF, 0x13212A}},  // the lake
    {0xF7F1E4, {0xF7FAF7, 0xE9ECE6, 0x2C3842}},  // its ripples
};

void outside_tile(Canvas &c, tc::Mode m) {
  const theme::Palette &pal = theme::palette(m);
  RRect tile{0, 0, (float)kSideW, (float)kFloorH, 24, 60, 24, 60};
  c.clear(pal.outside, 0);
  c.fill_rrect(tile, pal.outside);
  Paint pt{};
  pt.mode = (int)m;
  const boardart::Group &g = boardart::kOutsideTile;
  c.set_clip(&tile);
  for (int i = 0; i < g.n; i++) {
    const boardart::Shape &s = g.shapes[i];
    Color col = boardart::colour(s, pt);
    for (const Recolour &r : kOutsideRecolour)
      if (s.rgb[0] == r.board) col = hex(r.rgb[pt.mode < 0 || pt.mode > 2 ? 0 : pt.mode]);
    boardart::draw_shape(c, s, col);
  }
  c.set_clip(nullptr);
  c.multiply_alpha(0.9f);
}

// The doorbell's outline: radius 125 on top (a half circle over the 250 px width), 24 below. A
// rounded rectangle can't do this (its radius is capped at half the height), so it's two shapes,
// each clipped to its half.
// The flat one (H = kBellRowH): its left end is the half circle, about the ring.
static void arch(Canvas &c, float inset, Color col, float H) {
  const float W = (float)kSideW, R = W / 2;
  if (H < kFloorH) {
    const float a = H / 2 - inset, b = 24 - inset;
    c.fill_rrect(RRect{inset, inset, W - inset, H - inset, a, b, b, a}, col);
    return;
  }
  RRect upper{0, 0, W, R, 0, 0, 0, 0}, lower{0, R, W, H, 0, 0, 0, 0};
  c.set_clip(&upper);
  c.fill_circle(R, R, R - inset, col);
  c.set_clip(&lower);
  c.fill_rrect(RRect{inset, -100, W - inset, H - inset, 0, 0, 24 - inset, 24 - inset}, col);
  c.set_clip(nullptr);
}

void bell_tile(Canvas &c, tc::Mode m, bool pressed, int h) {
  const float H = (float)h;
  const theme::Palette &pal = theme::palette(m);
  c.clear(pal.doorbell, 0);
  if (pressed) {  // brief 10.1: gold outline on the doorbell when pressed
    arch(c, 0, pal.gold, H);
    arch(c, 5, pal.doorbell, H);
  } else {
    arch(c, 0, pal.doorbell, H);
  }
  c.multiply_alpha(0.8f);  // spec section 2: the doorbell's background at 80 percent
  // The ring, solid: a 92 px block at tile (79, 36.5), the ring's centre in it. The bell in it is
  // its own picture (bell).
  if (h < kFloorH) c.ring(H / 2, H / 2, 37, 31, pal.ring);
  else c.ring(kSideW / 2, 82.5f, 44, 36, pal.ring);
}

// The kitchen light's bulb (Mike, 2026-12-27): a round glass that narrows to the neck, three rows
// of screw thread and the tip.
void bulb(Canvas &c, Color glass, Color base, bool lit) {
  c.clear(glass, 0);
  const float x = kBulbW / 2.0f;
  if (lit) {
    c.fill_circle(x, 22, 21, glass);
    const gfx::Pt neck[] = {{x - 18.6f, 32}, {x + 18.6f, 32}, {x + 10, 46}, {x - 10, 46}};
    c.fill_polygon(neck, 4, glass);
  } else {  // up one side, round the top and down the other
    float px = x - 9, py = 45;
    for (int i = 0; i <= 25; i++) {
      const float a = (152 + i * 236 / 24.0f) * 0.0174533f;
      const float qx = i > 24 ? x + 9 : x + 19 * cosf(a), qy = i > 24 ? 45 : 22 + 19 * sinf(a);
      c.line(px, py, qx, qy, 3, glass);
      px = qx, py = qy;
    }
  }
  c.line(x - 8, 50.5f, x + 8, 50.5f, 4, base);
  c.line(x - 8, 56, x + 8, 56, 4, base);
  c.line(x - 3, 61, x + 3, 61, 4, base);
}

void bell(Canvas &c, Color col) {
  c.clear(col, 0);
  Paint pt{};
  pt.fg = col;
  boardart::draw(c, boardart::kBell, pt, 98 - kBellPicX, 55.5f - kBellPicY);
}

// ---------------------------------------------------------------------------------------------
// Icons and badges, from the boards at their design sizes.

void icon(Canvas &c, Icon i, Color fg) {
  float s = (float)c.width();
  c.clear(fg, 0);
  Paint pt{};
  pt.fg = fg;
  switch (i) {
    case Icon::PawIn: boardart::draw(c, boardart::kPawIn, pt); break;
    case Icon::PawOut: boardart::draw(c, boardart::kPawOut, pt); break;
    case Icon::Gear: boardart::draw(c, boardart::kGear, pt); break;
    case Icon::Caret: boardart::draw(c, boardart::kCaret, pt); break;
    case Icon::DropIn: boardart::draw(c, boardart::kDropIn, pt); break;
    case Icon::DropOut: boardart::draw(c, boardart::kDropOut, pt); break;
    case Icon::Close:  // Settings open: the gear turns into an X (not on the boards)
      c.line(s * 0.28f, s * 0.28f, s * 0.72f, s * 0.72f, s * 0.12f, fg);
      c.line(s * 0.72f, s * 0.28f, s * 0.28f, s * 0.72f, s * 0.12f, fg);
      break;
  }
}

// The heat and cooling arrows (Mike, 2026-11-06; shapes and colours from tools/temperature_mockups.py).
// Everything is in units of s, the arrow's size, about the disc's centre; cooling mirrors it upside down.
void request_arrow(gfx::Canvas &c, tc::Ask a, tc::ReqSource src, uint8_t arrow_opa) {
  using tc::Ask;
  const bool urgent = tc::ask_urgent(a), heat = tc::ask_heat(a), tenant = src == tc::ReqSource::Tenant;
  const Color plum = hex(0x3B1D2B), cream = hex(0xFFFAF0);
  Color col;  // the arrow's colour on a tenant's dark disc, or the prediction's disc colour
  if (tenant) {
    if (urgent) col = heat ? hex(0xFF4D4D) : hex(0x4DA3FF);
    else col = heat ? hex(0xFFA0A0) : hex(0x96C8FF);
  } else {
    if (urgent) col = heat ? hex(0xFF7A1A) : hex(0xA66BFF);
    else col = heat ? hex(0xFFC88C) : hex(0xDAC6FF);
  }
  Color disc = tenant ? plum : col;
  Color ink = tenant ? col : (urgent ? cream : plum);
  // The dim half of an urgent flash: the arrow fades toward the disc, which stays.
  Color arrow = arrow_opa >= 255 ? ink : gfx::mix(disc, ink, (float)arrow_opa / 255.0f);
  float r = (float)c.width() / 2, s = r * (urgent ? 1.3f : 1.15f), dir = heat ? 1.0f : -1.0f;
  float cx = r, cy = r + dir * r * 0.03f;  // a hair off centre, as on the mockups
  c.clear(disc, 0);
  c.fill_circle(r, r, r, disc);
  auto pt = [&](float x, float y) { return gfx::Pt{cx + x * s, cy + dir * y * s}; };
  auto head = [&](float top, float hw, float hh, float grow, Color k) {
    gfx::Pt p[3] = {pt(0, top - grow), pt(hw + grow * 1.3f, top + hh + grow * 0.7f),
                    pt(-hw - grow * 1.3f, top + hh + grow * 0.7f)};
    c.fill_polygon(p, 3, k);
  };
  float y0 = urgent ? 0.3f : -0.02f, y1 = 0.5f;
  gfx::Pt q0 = pt(-0.13f, y0), q1 = pt(0.13f, y1);
  c.fill_rrect(RRect{fminf(q0.x, q1.x), fminf(q0.y, q1.y), fmaxf(q0.x, q1.x), fmaxf(q0.y, q1.y), 0.06f * s,
                     0.06f * s, 0.06f * s, 0.06f * s},
               arrow);
  if (urgent) {
    head(-0.1f, 0.5f, 0.42f, 0, arrow);
    head(-0.56f, 0.5f, 0.42f, 0.1f, disc);  // a thin gap round the upper head, so there are two
    head(-0.56f, 0.5f, 0.42f, 0, arrow);
  } else {
    head(-0.5f, 0.44f, 0.44f, 0, arrow);
  }
}

void mail(Canvas &c, bool solid, Color fg, Color bg) {
  float s = (float)c.width(), m = s / 2;
  c.clear(fg, 0);
  if (solid) c.fill_circle(m, m, m, fg);
  else c.ring(m, m, m, m - s * 0.06f, fg);
  // The envelope, 16 x 12 on the 34 px badge, its flap meeting a little below the middle.
  Color ink = solid ? bg : fg;
  float x0 = s * 0.265f, x1 = s * 0.735f, y0 = s * 0.33f, y1 = s * 0.67f, yf = s * 0.53f, w = s * 0.055f;
  c.line(x0, y0, x1, y0, w, ink);
  c.line(x1, y0, x1, y1, w, ink);
  c.line(x1, y1, x0, y1, w, ink);
  c.line(x0, y1, x0, y0, w, ink);
  c.line(x0, y0, m, yf, w, ink);
  c.line(m, yf, x1, y0, w, ink);
}

void nomail(Canvas &c, Color ink, Color gap, const Color *disc) {
  float s = (float)c.width(), m = s / 2;
  c.clear(ink, 0);
  if (disc) c.fill_circle(m, m, m, *disc);
  c.ring(m, m, m, m - s * 0.06f, ink);
  // The envelope as on the mail badge.
  float x0 = s * 0.265f, x1 = s * 0.735f, y0 = s * 0.33f, y1 = s * 0.67f, yf = s * 0.53f, w = s * 0.055f;
  c.line(x0, y0, x1, y0, w, ink);
  c.line(x1, y0, x1, y1, w, ink);
  c.line(x1, y1, x0, y1, w, ink);
  c.line(x0, y1, x0, y0, w, ink);
  c.line(x0, y0, m, yf, w, ink);
  c.line(m, yf, x1, y0, w, ink);
  // The slash, top left to bottom right as on a "no" sign: a gap-coloured stroke first, kept inside the
  // ring, then the ink one out to the ring's inner edge.
  const float k = 0.7071f, r_gap = m * 0.64f, r_ink = m * 0.90f;
  c.line(m - r_gap * k, m - r_gap * k, m + r_gap * k, m + r_gap * k, s * 0.125f, gap);
  c.line(m - r_ink * k, m - r_ink * k, m + r_ink * k, m + r_ink * k, s * 0.085f, ink);
}

BadgeMark badge_mark(tc::Status st, tc::Sub sub) {
  using tc::Status;
  using tc::Sub;
  if (st == Status::Open && sub == Sub::Free) return BadgeMark::Ring;
  if (sub == Sub::Quiet && (st == Status::Open || st == Status::Busy || st == Status::Sleeping)) return BadgeMark::BellOff;
  if (sub == Sub::PreferNo && (st == Status::Busy || st == Status::Sleeping)) return BadgeMark::BellRed;
  return BadgeMark::Plain;
}

void badge(Canvas &c, int st, Color fg, Color bg, BadgeMark mark, Color red) {
  static const boardart::Group *const kBadges[6] = {&boardart::kBadgeOpen,     &boardart::kBadgeBusy,
                                                    &boardart::kBadgePrivate,  &boardart::kBadgeSleeping,
                                                    &boardart::kBadgeAway,     &boardart::kBadgeNoSignal};
  c.clear(fg, 0);
  Paint pt{};
  pt.fg = fg;
  pt.bg = bg;
  const float k = (float)c.width() / kBadge;  // the boards' badge is 80 px
  const bool open = st == (int)tc::Status::Open;
  const bool marked = mark != BadgeMark::Plain && (open || st == (int)tc::Status::Busy || st == (int)tc::Status::Sleeping);
  const boardart::Group &g = *kBadges[st >= 0 && st < 6 ? st : 5];
  if (!marked) {
    boardart::draw(c, g, pt, 0, 0, nullptr, nullptr, k);
    return;
  }
  if (mark == BadgeMark::Ring) {
    // Free passage (Mike, 2026-11-26): only a ring remains, the disc's own edge, as thick as the badge's
    // inner ring.
    c.ring(40 * k, 40 * k, 40 * k, (40 - 5.625f) * k, fg);
    return;
  }
  // The outer shape (Open's disc, the shield) as drawn; the doorbell where the symbol was. The
  // board's doorbell (54 px, the bell's box at 9-45 x 5.6-50.6) scaled into the symbol's place:
  // the disc's inner ring (r 22.5) for Open, the hourglass's box (x 31-49, y 22-50) for the shield.
  boardart::draw_shape(c, g.shapes[0], fg, 0, 0, k);
  const bool red_bell = mark == BadgeMark::BellRed;
  const float bs = open ? 0.74f : (red_bell ? 0.66f : 0.62f);  // the bell's scale: 33, 30 and 28 px tall
  const float cx = 40, cy = open ? 40.5f : 37;                 // where its box's centre goes
  const float bx = 27, by = 28.1f;                             // its box's centre on the board
  const Color ink = red_bell ? red : bg;
  boardart::draw_shape(c, boardart::kBell.shapes[0], ink, (cx - bx * bs) * k, (cy - by * bs) * k, bs * k);
  if (mark == BadgeMark::BellOff) {
    // The slash, top left to bottom right as on the no-mail badge: a stroke of the shape's colour
    // keeps it clear of the bell, then the glyph's stroke (the shield's own 3.9).
    // Open's is thinner than its check (4.5): the bell inside its disc is the larger, and must still show.
    const float w = open ? 4.5f : 3.906f, r = open ? 20.0f : 17.0f, d = r * 0.7071f;
    c.line((cx - d) * k, (cy - d) * k, (cx + d) * k, (cy + d) * k, (w + 3.5f) * k, fg);
    c.line((cx - d) * k, (cy - d) * k, (cx + d) * k, (cy + d) * k, w * k, bg);
  }
}

void forecast(Canvas &c, tc::Forecast f, bool night, Color ink) {
  using tc::Forecast;
  c.clear(ink, 0);
  Paint pt{};
  pt.fg = ink;
  const boardart::Group *g = nullptr;
  switch (f) {
    case Forecast::Sun: g = night ? &boardart::kFcMoon : &boardart::kFcSun; break;
    case Forecast::Moon: g = &boardart::kFcMoon; break;
    case Forecast::CloudSun: g = night ? &boardart::kFcCloudMoon : &boardart::kFcCloudSun; break;
    case Forecast::Clearing: g = night ? &boardart::kFcClearingMoon : &boardart::kFcClearing; break;
    case Forecast::Cloud: g = &boardart::kFcCloud; break;
    case Forecast::Rain: g = &boardart::kFcRain; break;
    case Forecast::HeavyRain: g = &boardart::kFcHeavyRain; break;
    case Forecast::Snow: g = &boardart::kFcSnow; break;
    case Forecast::Thunder: g = &boardart::kFcStorm; break;
    case Forecast::Unknown: break;
  }
  if (g) {
    boardart::draw(c, *g, pt);
    return;
  }
  const float u = kForecast / 48.0f;  // no forecast: a dash, in the icons' 48-unit drawing and stroke
  c.line(16 * u, 24 * u, 32 * u, 24 * u, 3.5f * u, ink);
}

void heat_sun(Canvas &c, bool rays, Color sun) {
  c.clear(sun, 0);
  Paint pt{};
  pt.fg = sun;
  boardart::draw(c, rays ? boardart::kFcHeatRays : boardart::kFcHeatDisc, pt);
}

// ---------------------------------------------------------------------------------------------
// Icicles: a thin ledge of ice along the top edge and icicles of varied length hanging from it,
// each a pale body in a deeper ice-blue rim (so it shows over the pale sky too) with a white
// streak down it; then the whole layer at 50 percent. The pattern is fixed (no randomness), as
// WeatherGate's is: it never shimmers.
//
// The screen draws any strip of rows on its own (icicles_cols), so each shape is cut down to the
// part of its outline that crosses the strip: the same edges, so the same crossings and the same
// pixels, without the outline's other points.

// One side of an icicle at t (0 at the ledge, 1 at the tip) is 0.5 w (1 - t)^0.85 from the
// middle. The power at the 17 points of an outline running to t = 1 and to t = 0.92, made once.
static const float *ice_pow(bool short_body) {
  static float tab[2][17];
  static bool made = false;
  if (!made) {
    for (int i = 0; i <= 16; i++) {
      tab[0][i] = powf(1 - 1.0f * i / 16, 0.85f);
      tab[1][i] = powf(1 - 0.92f * i / 16, 0.85f);
    }
    made = true;
  }
  return tab[short_body ? 1 : 0];
}

static void ice_shape(Canvas &c, float x, float w, float len, float lean, float inset, float top, float upto, Color col,
                      int ylo, int yhi) {
  const int kN = 16;
  const float *pw = upto < 1 ? ice_pow(true) : ice_pow(false);
  // The outline's rows: point i is at top + (len - top - inset) * t, rising with i. Only the
  // points from the last one at or above the strip to the first one at or below it matter.
  auto row_at = [&](int i) { return top + (len - top - inset) * (upto * i / kN); };
  if (row_at(kN) <= ylo || row_at(0) >= yhi) return;
  int ia = 0, ib = kN;
  while (ia < kN && row_at(ia + 1) <= ylo) ia++;
  while (ib > ia + 1 && row_at(ib - 1) >= yhi) ib--;
  gfx::Pt pts[2 * kN + 2];
  int n = 0;
  for (int side = -1; side <= 1; side += 2)
    for (int k = ia; k <= ib; k++) {
      int i = side < 0 ? k : ib + ia - k;
      float t = upto * i / kN, half = 0.5f * w * pw[i] - inset, cx = x + lean * t * t;
      if (half < 0) half = 0;
      pts[n++] = gfx::Pt{cx + side * half, top + (len - top - inset) * t};
    }
  c.fill_polygon(pts, n, col);
}

static void icicle(Canvas &c, const Icicle &e, Color rim, Color body, Color shine, int ylo, int yhi) {
  const float x = e.x, w = e.w, len = e.len, lean = e.lean;
  ice_shape(c, x, w, len, lean, 0, 0, 1, rim, ylo, yhi);
  if (len + 1 > ylo) c.fill_circle(x + lean, len - 1.2f, 1.6f, rim);  // a rounded tip
  ice_shape(c, x, w, len, lean, 1.5f, 0, 0.92f, body, ylo, yhi);
  // The streak: left of the middle, two thirds of the way down.
  ice_shape(c, x - 0.2f * w, 0.28f * w, len * 0.7f, lean * 0.5f, 0, 3, 1, shine, ylo, yhi);
}

int icicle_layout(Icicle *out, int max) {
  // Icicles grow in clusters, so the rhythm along the edge is uneven: a main icicle 10 to 18 px
  // wide with up to two smaller ones close beside it, then a gap, mostly short, now and then
  // long. Main icicles mostly 16 to 50 px long, about one in five longer, and the longest (up to
  // 92 px, and broader) over the upstairs tile's status side, x 150 to 380, reaching its top.
  int n = 0;
  auto put = [&](float x, float w, float len, float lean) {
    if (n < max) out[n] = Icicle{x, w, len, lean};
    n++;
  };
  uint32_t h = 2166136261u;
  auto next = [&h]() {
    h = (h ^ 0x9E3779B9u) * 16777619u;
    h ^= h >> 13;
    return (h & 0xFFFF) / 65535.0f;
  };
  for (float x = 6; x < kScreenW - 6;) {
    float r = next(), w = 10 + 8 * next(), lean = (next() - 0.5f) * 3;
    float len = 16 + 34 * r * r;
    if (r > 0.8f) len = 52 + 26 * next(), w += 3;
    if (x > 150 && x < 380 && r > 0.55f) len = 78 + 14 * next(), w = 15 + 6 * next();
    if (len > kIciclesH - 2) len = kIciclesH - 2;
    // The small ones first, so the main one is in front.
    float pick = next();
    int small = pick < 0.35f ? 0 : (pick < 0.75f ? 1 : 2);
    float side = next() < 0.5f ? -1.0f : 1.0f;
    for (int k = 0; k < small; k++, side = -side) {
      float sw = 5 + 4 * next(), sl = 10 + (0.2f + 0.3f * next()) * len;
      float sx = x + side * (0.5f * w + 0.3f * sw + 2 * next());
      put(sx, sw, sl, lean * 0.5f);
    }
    put(x, w, len, lean);
    float gap = next();
    x += 0.5f * w + 10 + (gap < 0.7f ? 16 * next() : 28 + 26 * next());
  }
  return n;
}

void icicles_cols(Canvas &c, const Icicle *ice, int n, int xa, int xb) {
  const Color rim = hex(0x8CC0DC), body = hex(0xDDF1FA), shine = hex(0xFFFFFF);
  // The rows this canvas can draw now: an open strip's, or all of them.
  const int ylo = c.draw_y0(), yhi = c.draw_y1();
  c.clear_cols(xa, xb, body, 0);
  // The ledge: 6 px with a gently wavy lower edge, rimmed like the icicles (rows 0 to 8). Its
  // lower edge has a point every 10 px; only those from a little left of the columns to a little
  // right of them are needed, closed along the top.
  if (ylo < 9) {
    int i0 = xa / 10 - 2, i1 = xb / 10 + 3;
    if (i0 < 0) i0 = 0;
    if (i1 > 80) i1 = 80;
    for (int pass = 0; pass < 2; pass++) {
      gfx::Pt band[2 + 81];
      int k = 0;
      band[k++] = gfx::Pt{i0 ? kScreenW * i0 / 80.0f : 0, 0};
      for (int i = i0; i <= i1; i++) {
        float x = kScreenW * i / 80.0f;
        band[k++] = gfx::Pt{x, (pass ? 4.5f : 6.0f) + 1.2f * sinf(x / 23.0f) + 0.8f * sinf(x / 9.0f)};
      }
      band[k++] = gfx::Pt{i1 < 80 ? kScreenW * i1 / 80.0f : (float)kScreenW, 0};
      c.fill_polygon(band, k, pass ? body : rim);
    }
  }
  for (int i = 0; i < n; i++) {
    const Icicle &e = ice[i];
    // Its reach: the outline leans by up to lean, its streak by half that, the tip by 1.6 px; and
    // a pixel or two for the smoothing. Wholly outside the columns or the rows, it changes nothing.
    float reach = 0.5f * e.w + fabsf(e.lean) + 3;
    if (e.x + reach < xa || e.x - reach > xb + 1 || e.len + 1 <= ylo) continue;
    icicle(c, e, rim, body, shine, ylo, yhi);
  }
}

void icicles(Canvas &c) {
  Icicle ice[kIciclesMax];
  int n = icicle_layout(ice, kIciclesMax);
  if (n > kIciclesMax) n = kIciclesMax;
  icicles_cols(c, ice, n, 0, c.width() - 1);
  c.multiply_alpha(kIciclesOpa / 256.0f);
}

// ---------------------------------------------------------------------------------------------
// Calendar: the spec's 24-unit marker drawings and 18/16/22-unit icons, strokes with round ends.

void cal_marker(Canvas &c, bool up, float x, float y, float size, Color fill, Color ink, Color edge) {
  const float k = size / 24.0f, cx = x + 12 * k, cy = y + 12 * k;
  auto seg = [&](float x0, float y0, float x1, float y1, float w) {
    c.line(x + x0 * k, y + y0 * k, x + x1 * k, y + y1 * k, w * k, ink);
  };
  if (up) {
    c.fill_circle(cx, cy, 11 * k, fill);
    c.ring(cx, cy, 12 * k, 10 * k, ink);  // r 11, stroke 2
    seg(7, 14.5f, 12, 9.5f, 2.6f);
    seg(12, 9.5f, 17, 14.5f, 2.6f);
  } else {
    c.fill_circle(cx, cy, 11.25f * k, fill);
    c.ring(cx, cy, 12 * k, 10.5f * k, edge);   // r 11.25, stroke 1.5
    c.ring(cx, cy, 9.75f * k, 8.25f * k, ink);  // r 9, stroke 1.5
    seg(7.5f, 10, 12, 14.5f, 2.4f);
    seg(12, 14.5f, 16.5f, 10, 2.4f);
  }
}

void cal_kind_marker(Canvas &c, tc::EventKind kind, bool up, float x, float y, float size, Color fill, Color ink,
                     Color edge) {
  const float k = size / 24.0f, cx = x + 12 * k, cy = y + 12 * k;
  if (up) {
    c.fill_circle(cx, cy, 11 * k, fill);
    c.ring(cx, cy, 12 * k, 10 * k, ink);
  } else {
    c.fill_circle(cx, cy, 11.25f * k, fill);
    c.ring(cx, cy, 12 * k, 10.5f * k, edge);
    c.ring(cx, cy, 9.75f * k, 8.25f * k, ink);
  }
  auto P = [&](float u) { return u * k; };
  if (kind == tc::EventKind::Birthday) {
    // A cake on a plate, one candle.
    c.fill_rrect(RRect{x + P(7), y + P(11.5f), x + P(17), y + P(16.5f), P(1), P(1), 0, 0}, ink);
    c.line(x + P(5.5f), y + P(17.6f), x + P(18.5f), y + P(17.6f), P(1.6f), ink);
    c.line(x + P(12), y + P(7.8f), x + P(12), y + P(10.6f), P(1.7f), ink);
    c.fill_circle(x + P(12), y + P(5.6f), P(1.3f), ink);
  } else {
    // Two rings, linked.
    c.ring(x + P(9.6f), y + P(13), P(4.6f), P(3.1f), ink);
    c.ring(x + P(14.4f), y + P(13), P(4.6f), P(3.1f), ink);
    c.fill_circle(x + P(9.6f), y + P(7.3f), P(1.2f), ink);  // the stone
  }
}

void cal_add_button(Canvas &c, bool up, float s, Color fill, Color ink, Color edge, Color accent, Color plus) {
  c.clear(accent, 0);
  // The ring: a 1.5 px dashed circle in a (s + 5) box 4 px up and left of the marker's.
  const float rc = 7 - 4 + (s + 5) / 2, r = (s + 5) / 2 - 0.75f;
  const float circ = 2 * kPi * r;
  const int n = (int)(circ / 5.5f + 0.5f);  // dashes about 3 px, gaps about 2.5
  for (int i = 0; i < n; i++) {
    float a0 = 2 * kPi * i / n, a1 = a0 + (3.0f - 1.5f) / r;  // the round ends add the other 1.5 px
    c.line(rc + r * cosf(a0), rc + r * sinf(a0), rc + r * cosf(a1), rc + r * sinf(a1), 1.5f, accent);
  }
  cal_marker(c, up, 7, 7, s, fill, ink, edge);
  // The badge: 13 px, centred 0.5 px outside the marker's top right corner, with a plus.
  const float bx = 7 + s + 0.5f, by = 7 - 0.5f;
  c.fill_circle(bx, by, 6.5f, accent);
  c.line(bx, by - 3.5f, bx, by + 3.5f, 1.8f, plus);
  c.line(bx - 3.5f, by, bx + 3.5f, by, 1.8f, plus);
}

void cal_pill(Canvas &c, Color fill, Color border, float bw, float radius, bool rl, bool rr) {
  const float w = (float)c.width(), h = (float)c.height();
  c.clear(fill, 0);
  float l = rl ? radius : 0, r = rr ? radius : 0;
  c.fill_rrect(RRect{0, 0, w, h, l, r, r, l}, border);
  float il = rl ? radius - bw : 0, ir = rr ? radius - bw : 0;
  c.fill_rrect(RRect{bw, bw, w - bw, h - bw, il, ir, ir, il}, fill);
}

void cal_icon(Canvas &c, CalIcon i, Color col) {
  c.clear(col, 0);
  auto poly = [&](const float (*p)[2], int n, float w, bool closed) {
    for (int k = 1; k < n; k++) c.line(p[k - 1][0], p[k - 1][1], p[k][0], p[k][1], w, col);
    if (closed) c.line(p[n - 1][0], p[n - 1][1], p[0][0], p[0][1], w, col);
  };
  switch (i) {
    case CalIcon::Prev: { const float p[3][2] = {{11, 3}, {5, 9}, {11, 15}}; poly(p, 3, 3, false); break; }
    case CalIcon::Next: { const float p[3][2] = {{7, 3}, {13, 9}, {7, 15}}; poly(p, 3, 3, false); break; }
    case CalIcon::Up: { const float p[3][2] = {{3, 12}, {9, 6}, {15, 12}}; poly(p, 3, 3, false); break; }
    case CalIcon::Down: { const float p[3][2] = {{3, 6}, {9, 12}, {15, 6}}; poly(p, 3, 3, false); break; }
    case CalIcon::Trash: {
      const float lid[2][2] = {{2.5f, 4}, {13.5f, 4}}, handle[4][2] = {{6, 4}, {6, 2.5f}, {10, 2.5f}, {10, 4}};
      const float can[4][2] = {{4, 4}, {4.7f, 13.5f}, {11.3f, 13.5f}, {12, 4}};
      poly(lid, 2, 1.8f, false);
      poly(handle, 4, 1.8f, false);
      poly(can, 4, 1.8f, false);
      c.line(6.5f, 6.5f, 6.5f, 11.5f, 1.8f, col);
      c.line(9.5f, 6.5f, 9.5f, 11.5f, 1.8f, col);
      break;
    }
    case CalIcon::Shift: {
      const float p[7][2] = {{11, 3}, {3, 12}, {8, 12}, {8, 18}, {14, 18}, {14, 12}, {19, 12}};
      poly(p, 7, 2.2f, true);
      break;
    }
    case CalIcon::Backspace: {
      const float p[5][2] = {{9, 3}, {23, 3}, {23, 19}, {9, 19}, {2, 11}};
      poly(p, 5, 2.2f, true);
      c.line(12.5f, 7.5f, 19.5f, 14.5f, 2.2f, col);
      c.line(19.5f, 7.5f, 12.5f, 14.5f, 2.2f, col);
      break;
    }
    case CalIcon::Repeat: {
      // Two arcs round the middle, each with an arrowhead at its end.
      const float w = (float)c.width(), cx = w / 2, cy = (float)c.height() / 2, r = w * 0.33f, sw = w / 9;
      for (int half = 0; half < 2; half++) {
        float a0 = kPi * (half ? 0.10f : 1.10f), a1 = a0 + kPi * 0.72f;
        float px = cx + r * cosf(a0), py = cy + r * sinf(a0);
        for (int i = 1; i <= 8; i++) {
          float a = a0 + (a1 - a0) * i / 8, qx = cx + r * cosf(a), qy = cy + r * sinf(a);
          c.line(px, py, qx, qy, sw, col);
          px = qx;
          py = qy;
        }
        // The arrowhead, along the circle's direction at the end.
        float tx = -sinf(a1), ty = cosf(a1), nx = cosf(a1), ny = sinf(a1), L = w * 0.22f;
        c.line(px, py, px - tx * L + nx * L * 0.7f, py - ty * L + ny * L * 0.7f, sw, col);
        c.line(px, py, px - tx * L - nx * L * 0.7f, py - ty * L - ny * L * 0.7f, sw, col);
      }
      break;
    }
    case CalIcon::Minus:
    case CalIcon::Plus: {
      const float w = (float)c.width(), h = (float)c.height(), sw = w / 7;
      c.line(w * 0.2f, h / 2, w * 0.8f, h / 2, sw, col);
      if (i == CalIcon::Plus) c.line(w / 2, h * 0.2f, w / 2, h * 0.8f, sw, col);
      break;
    }
    case CalIcon::Mic: {
      // Voice notes (DESIGN 2.1), on 22 x 22: an 8 x 12 capsule, the U of the stand under it, the stem
      // and the base line.
      const float w = (float)c.width(), cx = w / 2;
      c.fill_rrect(RRect{cx - 4, 1.5f, cx + 4, 13.5f, 4, 4, 4, 4}, col);
      const float r = 6.5f, cy = 9.5f, sw = 1.8f;
      float px = cx + r, py = cy;
      for (int k = 1; k <= 10; k++) {  // the lower half circle, right to left
        float a = kPi * k / 10, qx = cx + r * cosf(a), qy = cy + r * sinf(a);
        c.line(px, py, qx, qy, sw, col);
        px = qx;
        py = qy;
      }
      c.line(cx, cy + r, cx, 19.5f, sw, col);
      c.line(cx - 4.5f, 20, cx + 4.5f, 20, sw, col);
      break;
    }
  }
}

// ---------------------------------------------------------------------------------------------
// The date strip's day icons (Mike, 2026-10-25): drawn in a 44-unit box, their own colours.

// For size (its pixels are canvas.cpp's, at -O2): code is copied into PSRAM in 64 KB pages, and
// this keeps the firmware under the next one (2026-12-28).
#pragma GCC push_options
#pragma GCC optimize("Os")
void day_icon(Canvas &c, tc::DayIcon icon, float x, float y, float size) {
  const float k = size / 44.0f;
  auto X = [&](float u) { return x + u * k; };
  auto Y = [&](float u) { return y + u * k; };
  auto L = [&](float x0, float y0, float x1, float y1, float w, Color col) { c.line(X(x0), Y(y0), X(x1), Y(y1), w * k, col); };
  auto D = [&](float cx, float cy, float r, Color col) { c.fill_circle(X(cx), Y(cy), r * k, col); };
  auto POLY = [&](const float (*p)[2], int n, Color col) {
    gfx::Pt pts[24];
    for (int i = 0; i < n && i < 24; i++) pts[i] = gfx::Pt{X(p[i][0]), Y(p[i][1])};
    c.fill_polygon(pts, n < 24 ? n : 24, col);
  };
  const Color cream = hex(0xFBF1DC), red = hex(0xC8372D), blue = hex(0x2F4A8A), gold = hex(0xE8B23A);
  const Color green = hex(0x2F7A44), brown = hex(0x8A5A34), steel = hex(0xB9C2C9), pink = hex(0xE9A0B4);
  switch (icon) {
    case tc::DayIcon::Tree: {  // Christmas (Mike, 2026-10-31; the boards had holly)
      c.fill_rect(X(19.5f), Y(35), X(24.5f), Y(42), brown);
      const float tiers[3][3][2] = {{{6, 37}, {38, 37}, {22, 18}}, {{9, 29}, {35, 29}, {22, 11}}, {{12, 21}, {32, 21}, {22, 5}}};
      const Color shades[3] = {hex(0x2F7A44), hex(0x378A4E), hex(0x409A58)};
      for (int i = 0; i < 3; i++) POLY(tiers[i], 3, shades[i]);
      const struct {
        float x, y;
        Color col;
      } balls[6] = {{14, 34, red}, {29, 33, gold}, {21, 30.5f, hex(0x7FB7E0)}, {17, 25, gold}, {27, 24, red}, {22, 16.5f, pink}};
      for (const auto &b : balls) D(b.x, b.y, 1.6f, b.col);
      float star[10][2];
      for (int i = 0; i < 10; i++) {
        float a = -kPi / 2 + kPi * i / 5, r = i % 2 ? 1.9f : 4.4f;
        star[i][0] = 22 + cosf(a) * r;
        star[i][1] = 5.5f + sinf(a) * r;
      }
      POLY(star, 10, gold);
      break;
    }
    case tc::DayIcon::Washington: {  // Presidents' Day: his bust on a gold coin, facing left
      D(22, 22, 19.5f, gold);
      c.ring(X(22), Y(22), 19.5f * k, 17.6f * k, hex(0xC9932A));
      const float bust[][2] = {{23, 6.5f},  {19, 7.5f},     {16.5f, 10},  {15.5f, 13},   {15.6f, 14.6f}, {13, 18.6f},
                               {15.2f, 19.4f}, {15, 21},    {15.6f, 22.3f}, {15.2f, 23.8f}, {16.4f, 26},  {19, 27.2f},
                               {19.6f, 29.5f}, {16.5f, 32.5f}, {14, 36.5f}, {30, 36.5f},   {30.5f, 32},   {27.5f, 29.5f},
                               {29.8f, 27.5f}, {30.6f, 24},  {29.2f, 20.5f}, {29.5f, 15},  {27.5f, 9}};
      POLY(bust, 23, hex(0x8A5A1E));
      D(25, 16.5f, 2.2f, hex(0xA87A2E));  // the rolled hair over his ear
      const float bow[][2] = {{29.5f, 23}, {33, 21}, {33, 25}};
      POLY(bow, 3, hex(0x5E3A12));  // the ribbon on his queue
      D(18, 14.8f, 0.7f, hex(0x5E3A12));
      break;
    }
    case tc::DayIcon::JuneteenthFlag: {  // the holiday's own flag (Mike, 2026-10-31)
      L(7, 5, 7, 41, 2.6f, cream);  // the pole
      D(7, 4.5f, 2.2f, gold);
      c.fill_rect(X(8.5f), Y(8), X(39), Y(30), blue);
      // The burst around the star: a white twelve-point star with a blue one inside it, for an outline.
      float burst[24][2];
      for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < 24; i++) {
          float a = -kPi / 2 + kPi * i / 12, r = (i % 2 ? 4.2f : 6.4f) - pass * 1.3f;
          burst[i][0] = 23.75f + cosf(a) * r;
          burst[i][1] = 16 + sinf(a) * r;
        }
        POLY(burst, 24, pass ? blue : cream);
      }
      // The red lower half, below an arc that rises toward the middle: a new horizon.
      float red_part[11][2];
      for (int i = 0; i < 9; i++) {
        float t = i / 8.0f, u = 2 * t - 1;
        red_part[i][0] = 8.5f + t * 30.5f;
        red_part[i][1] = 20.5f + 3.5f * u * u;
      }
      red_part[9][0] = 39, red_part[9][1] = 30;
      red_part[10][0] = 8.5f, red_part[10][1] = 30;
      POLY(red_part, 11, red);
      float star[10][2];
      for (int i = 0; i < 10; i++) {
        float a = -kPi / 2 + kPi * i / 5, r = i % 2 ? 1.3f : 3.2f;
        star[i][0] = 23.75f + cosf(a) * r;
        star[i][1] = 16 + sinf(a) * r;
      }
      POLY(star, 10, cream);
      break;
    }
    case tc::DayIcon::FoldedFlag: {  // Memorial Day: the folded flag in its case
      const float frame[][2] = {{1.5f, 36}, {42.5f, 36}, {22, 15.5f}};
      POLY(frame, 3, hex(0xB98A4A));  // light wood, to stand out from the strip
      const float field[][2] = {{5.5f, 33.8f}, {38.5f, 33.8f}, {22, 17.3f}};
      POLY(field, 3, blue);
      const float rows[4][3] = {{31, 10, 7}, {27.5f, 14, 5}, {24, 18, 3}, {20.5f, 22, 1}};  // y, first x, count
      for (const auto &r : rows)
        for (int i = 0; i < (int)r[2]; i++) D(r[1] + 4 * i, r[0], 0.95f, cream);
      break;
    }
    case tc::DayIcon::Pledge: {  // Veterans Day: a veteran in uniform, hand on heart
      const float coat_edge[][2] = {{10.6f, 18.2f}, {33.4f, 18.2f}, {35, 24}, {32.4f, 44}, {11.6f, 44}, {9, 24}};
      POLY(coat_edge, 6, cream);
      const float coat[][2] = {{12, 19.5f}, {32, 19.5f}, {33.5f, 24}, {31, 43}, {13, 43}, {10.5f, 24}};
      POLY(coat, 6, blue);
      c.fill_rect(X(20), Y(14), X(24), Y(19.5f), cream);  // the neck
      D(22, 10.5f, 5.2f, cream);
      const float cap[][2] = {{16.4f, 9.2f}, {27.6f, 9.2f}, {26.6f, 5}, {17.4f, 5.6f}};
      POLY(cap, 4, blue);
      for (int i = 0; i < 3; i++) D(22, 31 + i * 4.5f, 0.85f, gold);  // the buttons
      L(13, 21, 14.5f, 32, 6.4f, cream);  // the arm, outlined, up to the heart
      L(14.5f, 32, 26, 25.5f, 6.4f, cream);
      L(13, 21, 14.5f, 32, 4.4f, blue);
      L(14.5f, 32, 26, 25.5f, 4.4f, blue);
      D(26.5f, 25, 2.7f, cream);  // the hand
      break;
    }
    case tc::DayIcon::Fireworks: {
      struct Burst {
        float cx, cy, r;
        Color col;
      } bursts[3] = {{16, 17, 12, gold}, {32, 13, 8, red}, {30, 32, 8, cream}};
      for (const Burst &b : bursts) {
        for (int i = 0; i < 10; i++) {
          float a = 2 * kPi * i / 10;
          L(b.cx + cosf(a) * b.r * 0.35f, b.cy + sinf(a) * b.r * 0.35f, b.cx + cosf(a) * b.r, b.cy + sinf(a) * b.r, 2.2f, b.col);
        }
        D(b.cx, b.cy, 1.8f, b.col);
      }
      break;
    }
    case tc::DayIcon::Flag: {
      L(7, 5, 7, 41, 2.6f, cream);  // the pole
      D(7, 4.5f, 2.2f, gold);
      // Thirteen stripes, red first, and the blue canton over the top seven.
      const float top = 8, sh = 22.0f / 13;
      c.fill_rect(X(8.5f), Y(top), X(39), Y(top + 13 * sh), cream);
      for (int i = 0; i < 13; i += 2) c.fill_rect(X(8.5f), Y(top + i * sh), X(39), Y(top + (i + 1) * sh), red);
      c.fill_rect(X(8.5f), Y(top), X(22), Y(top + 7 * sh), blue);
      for (int r = 0; r < 3; r++)
        for (int q = 0; q < 3; q++) D(11 + q * 4.3f, 10.6f + r * 3.6f, 0.9f, cream);
      break;
    }
    case tc::DayIcon::Dove: {
      const float body[][2] = {{4, 27}, {12, 23}, {20, 22}, {27, 17}, {31, 12}, {35, 11}, {37, 14}, {34, 18},
                               {32, 24}, {26, 29}, {17, 31}, {10, 31}};
      POLY(body, 12, cream);
      const float wing[][2] = {{14, 23}, {17, 11}, {23, 6}, {25, 14}, {24, 21}};
      POLY(wing, 5, hex(0xE6DCC6));
      const float beak[][2] = {{36.5f, 11.5f}, {41, 13.5f}, {36.5f, 14.5f}};
      POLY(beak, 3, gold);
      D(33.5f, 13, 0.9f, hex(0x2A2A2A));
      L(38, 16, 43, 23, 1.6f, green);  // the olive branch
      D(41, 18.5f, 1.6f, green);
      D(42.5f, 21.5f, 1.4f, green);
      break;
    }
    case tc::DayIcon::Labor: {  // Labor Day, in the 1930s manner: an arm raising a hammer over a gear
      for (int i = 0; i < 8; i++) {
        float a = kPi * i / 4, cs = cosf(a), sn = sinf(a);
        float tooth[4][2];
        const float corner[4][2] = {{12.5f, -2.4f}, {17.5f, -2.4f}, {17.5f, 2.4f}, {12.5f, 2.4f}};
        for (int j = 0; j < 4; j++) {
          tooth[j][0] = 22 + corner[j][0] * cs - corner[j][1] * sn;
          tooth[j][1] = 25 + corner[j][0] * sn + corner[j][1] * cs;
        }
        POLY(tooth, 4, gold);
      }
      D(22, 25, 14, gold);
      D(22, 25, 7.5f, hex(0x9A6A1E));
      const float arm[][2] = {{15, 44}, {23, 44}, {25.5f, 26}, {18.5f, 25}};
      POLY(arm, 4, cream);
      D(22, 22.5f, 4.6f, cream);  // the fist
      // The hammer: its handle runs up and left from the fist, its head across the top end.
      const float hx = 12.5f, hy = 6.5f, dx = -0.548f, dy = -0.836f;  // the handle's direction
      L(22, 21, hx, hy, 2.6f, brown);
      const float head[4][2] = {{hx - 5.5f * dy + 2.4f * dx, hy + 5.5f * dx + 2.4f * dy},
                                {hx - 5.5f * dy - 2.4f * dx, hy + 5.5f * dx - 2.4f * dy},
                                {hx + 5.5f * dy - 2.4f * dx, hy - 5.5f * dx - 2.4f * dy},
                                {hx + 5.5f * dy + 2.4f * dx, hy - 5.5f * dx + 2.4f * dy}};
      POLY(head, 4, steel);
      break;
    }
    case tc::DayIcon::Ship: {
      const float hull[][2] = {{5, 28}, {39, 28}, {34, 36}, {10, 36}};
      POLY(hull, 4, brown);
      L(22, 6, 22, 28, 1.8f, cream);
      const float sail1[][2] = {{20.5f, 9}, {20.5f, 26}, {9, 26}};
      const float sail2[][2] = {{23.5f, 11}, {23.5f, 26}, {34, 26}};
      POLY(sail1, 3, cream);
      POLY(sail2, 3, cream);
      c.fill_rect(X(22.5f), Y(5), X(29), Y(9), red);  // a pennant
      for (int i = 0; i < 4; i++) L(4 + i * 10, 39.5f, 9 + i * 10, 39.5f, 2, hex(0x5B8FC9));
      break;
    }
    case tc::DayIcon::Leaf: {
      const float leaf[][2] = {{22, 4},  {25, 12}, {31, 8},  {30, 17}, {39, 15}, {35, 22}, {40, 26}, {31, 28},
                               {32, 34}, {24, 31}, {22, 38}, {20, 31}, {12, 34}, {13, 28}, {4, 26},  {9, 22},
                               {5, 15},  {14, 17}, {13, 8},  {19, 12}};
      POLY(leaf, 20, hex(0xD9692A));
      L(22, 30, 22, 42, 2, brown);  // the stem
      L(22, 30, 22, 10, 1.2f, hex(0xA9471B));
      L(22, 25, 31, 17, 1.0f, hex(0xA9471B));
      L(22, 25, 13, 17, 1.0f, hex(0xA9471B));
      break;
    }
    case tc::DayIcon::Cake: {
      c.fill_rrect(RRect{X(7), Y(24), X(37), Y(37), 2 * k, 2 * k, 1 * k, 1 * k}, pink);
      c.fill_rrect(RRect{X(11), Y(16), X(33), Y(24.5f), 2 * k, 2 * k, 0, 0}, cream);
      L(5, 38.5f, 39, 38.5f, 2.2f, cream);  // the plate
      for (int i = 0; i < 4; i++) D(9.5f + i * 8.3f, 25, 2.2f, cream);  // icing over the bottom tier
      for (int i = 0; i < 3; i++) {
        float cx = 15 + i * 7;
        L(cx, 10, cx, 15.5f, 2, i == 1 ? pink : hex(0x7FB7E0));
        D(cx, 7.5f, 1.8f, gold);
      }
      break;
    }
    case tc::DayIcon::Champagne: {
      // An anniversary (Mike, 2026-10-31): two flutes clinking, with confetti. Each flute is drawn
      // upright from its foot at (0, 0), then leaned toward the other.
      const float bowl[][2] = {{-4.5f, -27}, {4.5f, -27}, {3.5f, -15}, {1.5f, -11}, {-1.5f, -11}, {-3.5f, -15}};
      const float wine[][2] = {{-3.8f, -23}, {3.8f, -23}, {3, -15.5f}, {1.2f, -12.2f}, {-1.2f, -12.2f}, {-3, -15.5f}};
      const struct {
        float fx, fy, lean;
      } flutes[2] = {{12, 41, 0.28f}, {32, 41, -0.28f}};
      for (const auto &f : flutes) {
        const float cs = cosf(f.lean), sn = sinf(f.lean);
        auto at = [&](float px, float py, float &ux, float &uy) {
          ux = f.fx + px * cs - py * sn;
          uy = f.fy + px * sn + py * cs;
        };
        float p[6][2], ax, ay, bx, by;
        for (int i = 0; i < 6; i++) at(bowl[i][0], bowl[i][1], p[i][0], p[i][1]);
        POLY(p, 6, hex(0xF3EEE2));
        for (int i = 0; i < 6; i++) at(wine[i][0], wine[i][1], p[i][0], p[i][1]);
        POLY(p, 6, hex(0xF2CF6E));
        at(0, -11, ax, ay);
        at(0, -1, bx, by);
        L(ax, ay, bx, by, 1.6f, cream);  // the stem
        at(-5, -0.5f, ax, ay);
        at(5, -0.5f, bx, by);
        L(ax, ay, bx, by, 2, cream);  // the foot
      }
      const struct {
        float x, y, dx, dy;
        Color col;
      } bits[8] = {{6, 9, 2.2f, 1.2f, red},  {12, 4, 1.4f, -2, gold},  {21, 2.5f, 2.2f, 0.6f, hex(0x7FB7E0)},
                   {31, 4, 1.6f, 1.8f, pink}, {37, 9, -2, 1.4f, green}, {4, 18, 1.2f, 2, hex(0x7FB7E0)},
                   {39, 18, 1.8f, -1.4f, gold}, {26, 8, -1.4f, -1.6f, red}};
      for (const auto &b : bits) L(b.x, b.y, b.x + b.dx * 1.2f, b.y + b.dy * 1.2f, 2.4f, b.col);
      break;
    }
    default: break;
  }
}
#pragma GCC pop_options

}  // namespace art
