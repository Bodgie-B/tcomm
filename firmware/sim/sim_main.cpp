// Screenshot simulator: LVGL 8.4 compiled for the PC, drawing into memory, driven by the same
// controller, demo and interface code as the panel. Writes one raw RGB file per scenario; the
// build script turns them into PNGs in docs/screens.
//   sim.exe <output folder>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "app/controller.h"
#include "app/demo.h"
#include "app/mem_files.h"
#include "app/panel_app.h"
#include "core/civil.h"
#include "core/comfort_chart.h"
#include "core/file_send.h"
#include "core/screen_shot.h"
#include "core/outside_log.h"
#include "lvgl.h"
#include "ui/fonts/fonts.h"
#include "ui/ui.h"
#include "ui/ui_capture.h"
#include "ui/ui_internal.h"  // text_width and B20, to find the own tile's chevron

using namespace tc;

static lv_color_t g_fb[800 * 480];
static lv_color_t g_draw[800 * 480];

// Every pixel LVGL redraws goes through flush: the count is what a frame costs on the panel (the
// comfort chart's zoom reports it; Mike, 2026-11-18).
static long g_flush_px = 0;

static void flush(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *px) {
  g_flush_px += (long)(a->x2 - a->x1 + 1) * (a->y2 - a->y1 + 1);
  for (int y = a->y1; y <= a->y2; y++)
    for (int x = a->x1; x <= a->x2; x++) g_fb[y * 800 + x] = *px++;
  lv_disp_flush_ready(d);
}

class SimPlatform : public Platform {
 public:
  uint32_t mono = 1000;
  WallTime w;
  int32_t offset = -4 * 3600;
  Demo *demo = nullptr;
  uint32_t r = 7;
  uint32_t mono_ms() override { return mono; }
  WallTime wall() override { return w; }
  void set_wall(uint32_t u, uint8_t q) override { w = WallTime{true, u, q}; }
  int32_t utc_offset(uint32_t) override { return offset; }
  void radio_send(uint8_t to, const uint8_t *d, size_t n) override {
    if (demo) demo->from_panel(to, d, n);
  }
  void play(Sound, uint8_t) override {}
  void set_backlight(uint8_t) override {}
  bool pres = false;  // the presence sensor, as a shot sets it (Mike, 2026-11-11)
  bool presence() override { return pres; }
  uint32_t random32() override { return r = r * 1103515245u + 12345u; }
  // The main screen drawn off-screen for the phone's picture (Mike, 2026-12-15), as on the panel.
  int screen_rows(int y0, int n, uint16_t *band, int band_rows, bool (*row)(void *, int, const uint16_t *), void *ctx,
                  uint8_t &flags) override {
    return ui::main_screen_rows(y0, n, band, band_rows, row, ctx, &flags);
  }
  uint8_t *read_file(const char *name, size_t &len) override { return files.read(*this, name, len); }
  void write_file(const char *name, uint8_t *buf, size_t len) override { files.write(*this, name, buf, len); }
  // The SD card's append and edit, in memory (comfort.csv). Mike, 2026-11-06: the chart's REMOVE marks
  // a line, it never erases one.
  void append_line(const char *name, const char *header, const char *line) override {
    std::vector<uint8_t> &f = files.files[name];
    if (f.empty()) f.insert(f.end(), header, header + strlen(header));
    f.insert(f.end(), line, line + strlen(line));
  }
  void set_csv_field(const char *name, uint32_t n, int column, const char *value) override {
    auto it = files.files.find(name);
    if (it == files.files.end()) return;
    std::string text(it->second.begin(), it->second.end()), out;
    char key[16];
    std::snprintf(key, sizeof(key), "%u,", (unsigned)n);
    size_t pos = 0;
    while (pos < text.size()) {
      size_t e = text.find('\n', pos);
      if (e == std::string::npos) e = text.size() - 1;
      std::string ln = text.substr(pos, e + 1 - pos);
      if (ln.compare(0, strlen(key), key) == 0) {
        size_t a = 0;
        for (int c = 0; c < column && a != std::string::npos; c++) {
          a = ln.find(',', a);
          if (a != std::string::npos) a++;
        }
        if (a != std::string::npos) {
          size_t b = ln.find_first_of(",\n", a);
          ln = ln.substr(0, a) + value + ln.substr(b == std::string::npos ? ln.size() : b);
        }
      }
      out += ln;
      pos = e + 1;
    }
    it->second.assign(out.begin(), out.end());
  }
  MemFiles files;
};

struct Harness {
  SimPlatform host;
  Controller panel{host};
  Demo demo{host};
  PanelApp app{panel, host, &demo};
  Harness() { host.demo = &demo; }
};

static std::unique_ptr<Harness> g_h;

// The interface keeps one Actions pointer; this forwards to whichever harness is current.
class Proxy : public ui::Actions {
 public:
  void choose_status(Status s) override { g_h->app.choose_status(s); }
  void start_timer(Status s, uint32_t t, Status f) override { g_h->app.start_timer(s, t, f); }
  void choose_sub(Sub s) override { g_h->app.choose_sub(s); }
  void tap_bell() override { g_h->app.tap_bell(); }
  void tap_light(const char *pick, int lamp) override { g_h->app.tap_light(pick, lamp); }
  void tap_dog() override { g_h->app.tap_dog(); }
  void tap_mail() override { g_h->app.tap_mail(); }
  void tap_nomail() override { g_h->app.tap_nomail(); }
  void comfort_answer(Feel f, Ask a, AskSent s) override { g_h->app.comfort_answer(f, a, s); }
  void tap_requests() override { g_h->app.tap_requests(); }
  void tap_acted() override { g_h->app.tap_acted(); }
  bool comfort_remove(uint32_t n) override { return g_h->app.comfort_remove(n); }
  uint8_t *read_file(const char *name, size_t &len) override { return g_h->app.read_file(name, len); }
  void free_file(uint8_t *p) override { g_h->app.free_file(p); }
  void set_note(const char *t, uint32_t d) override { g_h->app.set_note(t, d); }
  void clear_note() override { g_h->app.clear_note(); }
  void answer(bool y) override { g_h->app.answer(y); }
  // Mike, 2026-11-07: the simulator pretends an updater is installed, and counts the two ways to start it.
  bool updater_installed() override { return true; }
  void start_updater() override { n_this++; }
  void start_updater_both() override { n_both++; }
  int n_this = 0, n_both = 0;
  void dismiss_banner() override { g_h->app.dismiss_banner(); }
  void apply_settings(const Settings &s) override { g_h->app.apply_settings(s); }
  void set_clock_local(int64_t l) override { g_h->app.set_clock_local(l); }
  void clean_screen(bool on) override { g_h->app.clean_screen(on); }
  void preview(Sound s, uint8_t v) override { g_h->app.preview(s, v); }
  ui::DemoInfo demo_info() override { return g_h->app.demo_info(); }
  void demo(ui::DemoAction a) override { g_h->app.demo(a); }
  uint32_t save_event(const Event &e) override { return g_h->app.save_event(e); }
  bool delete_event(uint32_t id) override { return g_h->app.delete_event(id); }
  bool restore_event(uint32_t id) override { return g_h->app.restore_event(id); }
  uint32_t save_occurrence(uint32_t s, int32_t d, const Event &e) override { return g_h->app.save_occurrence(s, d, e); }
  bool delete_occurrence(uint32_t s, int32_t d) override { return g_h->app.delete_occurrence(s, d); }
  bool restore_occurrence(uint32_t s, int32_t d) override { return g_h->app.restore_occurrence(s, d); }
} g_proxy;

// A finger: tap() presses for 100 ms at a point, then lets go.
static lv_point_t g_touch = {0, 0};
static bool g_pressed = false;
static bool g_awake = true;  // false: let the idle timers run (the calendar's auto close)

static void touch_read(lv_indev_drv_t *, lv_indev_data_t *d) {
  d->point = g_touch;
  d->state = g_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void pump(int ms);

static void tap(int x, int y, int after = 250) {
  g_touch = {(lv_coord_t)x, (lv_coord_t)y};
  g_pressed = true;
  pump(100);
  g_pressed = false;
  pump(after);
}

// A finger dragging up by dy pixels (scrolls a sheet), in small steps.
static void drag_up(int x, int y, int dy) {
  g_touch = {(lv_coord_t)x, (lv_coord_t)y};
  g_pressed = true;
  pump(60);
  for (int i = 1; i <= 10; i++) {
    g_touch = {(lv_coord_t)x, (lv_coord_t)(y - dy * i / 10)};
    pump(40);
  }
  g_pressed = false;
  pump(400);
}

static void long_press(int x, int y, int ms = 800, int after = 250) {
  g_touch = {(lv_coord_t)x, (lv_coord_t)y};
  g_pressed = true;
  pump(ms);
  g_pressed = false;
  pump(after);
}

static void pump(int ms) {
  if (g_awake) lv_disp_trig_activity(nullptr);  // keep the sheets' idle timers from firing
  for (int t = 0; t < ms; t += 20) {
    Harness &h = *g_h;
    h.host.mono += 20;
    h.panel.tick();
    h.demo.tick();
    ui::Frame f{&h.panel.view(), &h.panel.settings(), h.panel.own(), h.host.wall(), h.host.offset, h.host.mono,
                &h.panel};
    ui::render(f);
    while (ui::run_art_job()) {}  // the panel draws these on its other core; here, at once
    lv_tick_inc(20);
    lv_timer_handler();
  }
}

static std::string g_out;

// The heat and cooling arrows (requests.h) put straight into this panel's state, as if sent; the last
// one is the newest. A shot of an urgent arrow waits for the lit half of its flash.
static void put_arrows(std::initializer_list<Ask> asks, bool acted = false) {
  RequestState rs = {};
  uint32_t now = g_h->host.w.utc;
  for (Ask a : asks) rs.a[rs.n++] = ReqArrow{(uint8_t)a, (uint8_t)ReqSource::Tenant, now};
  if (acted) rs.acted = now;
  rs.since = now;
  rs.ver = 1;
  g_h->panel.restore_requests(rs);
}
static void wait_lit() {
  while ((g_h->host.mono / kFlashHalfMs) & 1) pump(20);
}

// How many pixels on the screen differ from a fresh drawing of everything. With the simulator
// redrawing only what was marked (full_refresh off, as on the panel), 0 means nothing that changed
// was left unmarked. Mike, 2026-11-18: the comfort chart's zoom marks only its plot.
static long stale_pixels() {
  static lv_color_t was[800 * 480];
  lv_refr_now(nullptr);
  std::memcpy(was, g_fb, sizeof(was));
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(nullptr);
  long n = 0;
  for (int i = 0; i < 800 * 480; i++)
    if (was[i].full != g_fb[i].full) n++;
  return n;
}

static void capture(const char *name) {
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(nullptr);
  std::string path = g_out + "/" + name + ".rgb";
  FILE *f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  for (int i = 0; i < 800 * 480; i++) {
    uint16_t v = g_fb[i].full;
    // 5 and 6 bits to 8 as a display shows them: the top bits repeated, so 31 is 255, not 248.
    uint8_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
    uint8_t rgb[3] = {(uint8_t)(r << 3 | r >> 2), (uint8_t)(g << 2 | g >> 4), (uint8_t)(b << 3 | b >> 2)};
    std::fwrite(rgb, 1, 3, f);
  }
  std::fclose(f);
  std::printf("%s\n", name);
}

static uint32_t at(int y, int mo, int d, int hh, int mm, int32_t off) {
  return (uint32_t)(seconds_from_civil(y, mo, d, hh, mm, 0) - off);
}

// About 90 made-up comfort answers for the chart's shots (Mike, 2026-11-06): three weeks from
// 2026-10-20, offset 0, each part of the day, all five answers; a hot or cold day gets the warm or
// cool answers as in tools/temperature_mockups.py. Answers 17 and 52 were removed.
struct SeedDot {
  uint32_t n;
  float t, rh;
  bool removed;
};
static SeedDot g_seed[90];
static int g_seeded = 90;
// The defaults are the first shots' spread (most of the chart). The zoom's shots (Mike, 2026-11-18)
// use a tight group, as a real house gives: a few degrees and a narrow band of humidity.
static void seed_comfort(int count = 90, float t_lo = 62.5f, float t_hi = 79.0f, float rh_lo = 0.33f, float rh_hi = 0.62f) {
  g_seeded = count;
  static const int kHours[4] = {23, 7, 12, 19};  // NIGHT, MORNING, MIDDAY, EVENING
  static const float kNeutral[4] = {68.8f, 72.2f, 71.0f, 70.4f};
  uint32_t r = 11;
  const auto rnd = [&r](float lo, float hi) {
    r = r * 1103515245u + 12345u;
    return lo + (hi - lo) * (float)((r >> 8) & 0xFFFF) / 65535.0f;
  };
  for (int i = 0; i < count; i++) {
    int part = i % 4 == 0 ? 0 : (i % 4 == 1 ? 1 : (i % 4 == 2 ? 3 : (i % 8 == 3 ? 2 : 3)));
    ComfortAnswer a = {};
    a.n = (uint32_t)i + 1;
    int day = i * 21 / 90;
    int mins = (int)rnd(0, 55);
    a.utc = at(2026, 10, 20 + day, kHours[part] % 24, mins, 0);
    a.offset = 0;
    a.clock_q = kClockManual;
    float t = rnd(t_lo, t_hi), rh = rnd(rh_lo, rh_hi);
    float g = grains_per_lb(t, rh * 100);
    float f = t + 0.045f * (g - 55) - kNeutral[part] + rnd(-1.3f, 1.3f);
    a.feel = (uint8_t)(f < -5 ? Feel::MuchTooCold : f < -1.7f ? Feel::TooCool : f < 1.7f ? Feel::JustRight : f < 5 ? Feel::TooWarm : Feel::MuchTooHot);
    a.status = (uint8_t)Status::Open;
    a.have = kHaveInside;
    a.in_t = (int16_t)(t * 10 + 0.5f);
    a.in_h = (uint16_t)(rh * 1000 + 0.5f);
    bool gone = a.n == 17 || a.n == 52;
    if (gone) a.removed = a.utc + 3600;
    g_seed[i] = SeedDot{a.n, a.in_t / 10.0f, a.in_h / 10.0f, gone};
    char line[kComfortLineMax];
    if (comfort_csv_line(a, line, sizeof(line))) g_h->host.append_line(kComfortFile, kComfortCsvHeader, line);
  }
  g_h->panel.set_comfort_count((uint32_t)count);  // as the panel restores it at start-up; REMOVE checks it
}
// Where answer n's dot sits on the chart's plot (screen pixels) with the whole chart showing, and
// its number's tap point.
static lv_point_t seed_xy(int i) {
  float g = grains_per_lb(g_seed[i].t, g_seed[i].rh);
  return {(lv_coord_t)(64 + (g_seed[i].t - kChartTMin) / (kChartTMax - kChartTMin) * 648 + 0.5f),
          (lv_coord_t)(404 - g / kChartGrMax * 320 + 0.5f)};
}
// The same in the view the chart shows now (Mike, 2026-11-18: it zooms in to the dots).
static lv_point_t seed_xy_now(int i) {
  float v[4];
  ui::detail::comfort_chart_peek(v);
  ChartView cv = {v[0], v[1], v[2], v[3]};
  return {(lv_coord_t)lroundf(chart_x(cv, g_seed[i].t, 64, 712)),
          (lv_coord_t)lroundf(chart_y(cv, grains_per_lb(g_seed[i].t, g_seed[i].rh), 84, 404))};
}
// A dot of a kept answer that no other dot is near, so a tap picks it. now: in the view showing,
// and where its card opens up and to the right of it (the touch test taps REMOVE from the dot).
static int lone_seed(int from, bool now = false) {
  const auto xy = [now](int i) { return now ? seed_xy_now(i) : seed_xy(i); };
  for (int i = from; i < g_seeded; i++) {
    if (g_seed[i].removed) continue;
    lv_point_t a = xy(i);
    bool lone = a.x > 120 && a.x < (now ? 500 : 560) && (!now || (a.y > 190 && a.y < 400));
    for (int j = 0; j < g_seeded && lone; j++) {
      lv_point_t b = xy(j);
      if (j != i && abs(a.x - b.x) < 30 && abs(a.y - b.y) < 30) lone = false;
    }
    if (lone) return i;
  }
  return from;
}
// The chart's zoom (Mike, 2026-11-18): 0 at rest, 1 on its opening hold, 2 gliding.
static int chart_phase() { return ui::detail::comfort_chart_peek(nullptr); }
// Lets a glide finish (and an opening hold run out first when through_hold).
static void chart_settle(bool through_hold = false) {
  for (int i = 0; i < 300 && (chart_phase() == 2 || (through_hold && chart_phase() == 1)); i++) pump(20);
  pump(100);
}
// The middle of chip i on the chart's title line (ui_chart.cpp lays them out the same way).
static int chart_chip_x(int i) {
  static const char *const kWords[5] = {"ALL", "NIGHT", "MORNING", "MIDDAY", "EVENING"};
  int x = 28 + ui::detail::text_width("DOWNSTAIRS COMFORT", ui::detail::J23) + 18;
  for (int k = 0; k < i; k++) x += ui::detail::text_width(kWords[k], ui::detail::B13) + 18 + 7;
  return x + (ui::detail::text_width(kWords[i], ui::detail::B13) + 18) / 2;
}

// Two made-up days of outside readings for the outside chart's shots (Mike, 2026-11-07): yesterday
// whole and today up to now, a reading every 15 minutes in the day's own local time, a smooth daily
// swing (warmest at 15:00) with the humidity moving opposite, the forecast changing during the day,
// and yesterday without 14:00 to 15:00 (a gap, as when the outside reading wasn't fresh). Written as
// day files through the platform, exactly as the panel's own log does.
static void seed_outside(uint32_t now, int32_t off) {
  const int64_t today = (int64_t)(now + off) / 86400;
  for (int back = 1; back >= 0; back--) {
    const uint32_t mid = (uint32_t)((today - back) * 86400 - off);
    char first[kOutsideNameLen];
    outside_file_name(mid, off, first);
    g_h->host.files.files.erase(first);  // the panel's own log of this quarter hour: the made-up day replaces it
    for (int q = 0; q < 96; q++) {
      uint32_t utc = mid + (uint32_t)q * kOutsideEveryS;
      if (utc > now) break;
      if (back == 1 && q >= 56 && q < 60) continue;  // the gap
      const float hr = q / 4.0f, c = std::cos(6.2831853f * (hr - 15.0f) / 24.0f);
      const float t = back ? 57.0f + 9.0f * c : 62.0f + 12.0f * c;
      const float rh = back ? 74.0f - 18.0f * c : 60.0f - 24.0f * c;
      Forecast fc;
      if (back) {
        fc = hr < 7 ? Forecast::Cloud : hr < 12 ? Forecast::Rain : hr < 16 ? Forecast::HeavyRain : hr < 20 ? Forecast::Clearing : Forecast::Moon;
        if (q == 48 || q == 49) fc = Forecast::Rain;  // 12:00 and 12:15: two Rain, two HeavyRain in that hour
      } else {
        fc = hr < 9 ? Forecast::Sun : hr < 13 ? Forecast::CloudSun : hr < 17 ? Forecast::Cloud : hr < 20 ? Forecast::Rain : Forecast::Clearing;
        if (q == 36) fc = Forecast::Sun;  // one odd reading at 09:00: the hour still shows CloudSun
      }
      OutsideSample smp = {};
      smp.utc = utc;
      smp.offset = off;
      smp.t = (int16_t)std::lround(t * 10.0f);
      smp.h = (uint8_t)std::lround(rh);
      smp.forecast = (uint8_t)fc;
      char name[kOutsideNameLen], line[96];
      outside_file_name(utc, off, name);
      if (outside_csv_line(smp, line, sizeof(line))) g_h->host.append_line(name, kOutsideCsvHeader, line);
    }
  }
}

struct Setup {
  int phase;
  uint32_t now;
  int32_t off = -4 * 3600;
  Floor me = Floor::Downstairs;
  Status mine;
  uint32_t mine_since;
  Status peer;
  uint32_t peer_since;
  int16_t my_t, my_h, peer_t, peer_h;
  Dog dog = Dog::None;
  int16_t out_t = 0;
  uint8_t out_h = 0;
  Forecast out_code = Forecast::Unknown;
  const char *phrase = nullptr;
  uint8_t warn = 0;  // WeatherGate's danger heat / danger cold flags
  int dog_min = 10;  // minutes a dog has been out when the shot starts
};

static bool g_sim_presence_fitted = false;  // the next start() puts the presence sensor on in Settings

static void start(const Setup &s) {
  ui::open_sheet(ui::Sheet::None);
  ui::show_calendar(ui::CalView::Closed, 0);
  g_h.reset(new Harness());
  Harness &h = *g_h;
  h.host.w = WallTime{s.now != 0, s.now, kClockManual};
  h.host.offset = s.off;
  Settings st;
  st.floor = s.me;
  st.presence_fitted = g_sim_presence_fitted;
  OwnState own;
  own.status = s.mine;
  own.since = s.mine_since;
  DogState dog;
  for (int i = 0; i < 2; i++)
    if ((uint8_t)s.dog & (1 << i)) dog.dog[i] = DogOne{true, s.now - (uint32_t)s.dog_min * 60u, 1};
  h.panel.begin(st, own, dog);
  h.panel.on_local_reading(true, s.my_t, (uint16_t)s.my_h);
  h.panel.force_phase(s.phase);
  h.demo.begin(h.panel);
  OwnState peer;
  peer.status = s.peer;
  peer.since = s.peer_since;
  h.demo.set_peer(peer, true, s.peer_t, (uint16_t)s.peer_h);
  pump(400);
  if (s.phrase) h.demo.gateway_outside(s.out_t, s.out_h, s.out_code, s.phrase, s.warn);
  pump(700);
}

// The calendar boards' sample events (October 2026). start -1: all day, length in days; else
// minutes. Each is saved on the panel of its floor, so the other one gets it by the radio.
struct CalFx {
  int day, start, len;
  bool up;
  const char *title, *notes;
};
const CalFx kMonthFx[] = {
    {3, 9 * 60, 60, true, "Yard sale", ""},
    {8, -1, 1, false, "Furnace filter", ""},
    {12, 18 * 60 + 30, 90, false, "Dinner", ""},
    {13, 14 * 60, 60, true, "Dentist", ""},
    {14, -1, 3, true, "Work trip, Denver", ""},
    {15, 15 * 60 + 30, 60, false, "Parcel", ""},
    {17, -1, 1, true, "Farmers mkt", ""},
    {20, 19 * 60, 90, false, "Book club", ""},
    {22, -1, 4, false, "Camping, Shenandoah", ""},
    {24, -1, 1, true, "Leaf pickup", ""},
    {28, 9 * 60, 120, true, "Furnace svc", ""},
    {31, 18 * 60, 120, true, "Trick-or-treat", ""},
};
const CalFx kWeekFx[] = {
    {12, 18 * 60 + 30, 90, false, "Dinner out", ""},
    {13, 14 * 60 + 30, 60, true, "Dentist", ""},
    {14, -1, 3, true, "Work trip, Denver", ""},
    {15, 15 * 60 + 30, 60, false, "Parcel pickup", "Ask neighbor, bring ID"},
    {17, 9 * 60, 180, true, "Farmers market", ""},
};
const CalFx kDayFx[] = {
    {14, -1, 3, true, "Work trip, Denver", ""},
    {15, 10 * 60, 30, true, "Call with contractor", ""},
    {15, 15 * 60 + 30, 60, false, "Parcel pickup", "ask neighbor, bring ID"},
    {15, 18 * 60 + 30, 120, true, "Dinner at Sam's", "bring dessert"},
};

template <size_t N>
static void load_events(const CalFx (&fx)[N]) {
  Harness &h = *g_h;
  bool me_up = h.panel.settings().floor == Floor::Upstairs;
  for (const CalFx &f : fx) {
    Event e;
    e.day = (int32_t)days_from_civil(2026, 10, f.day);
    e.all_day = f.start < 0;
    e.start_min = (int16_t)(f.start < 0 ? 0 : f.start);
    e.length = (uint16_t)f.len;
    std::snprintf(e.title, sizeof(e.title), "%s", f.title);
    std::snprintf(e.notes, sizeof(e.notes), "%s", f.notes);
    if (!(f.up == me_up ? h.panel.save_event(e) : h.demo.peer().save_event(e))) std::printf("  couldn't save %s\n", f.title);
    pump(100);  // the radio carries it across
  }
  pump(500);
  if (h.panel.events().count() != (int)N) std::printf("  calendar has %d events, not %d\n", h.panel.events().count(), (int)N);
}

// A series or a birthday, saved on this panel.
static uint32_t add_event(const char *title, int y, int m, int d, int start, int len, Repeat rep = Repeat::None,
                          EventKind kind = EventKind::Plain) {
  Event e;
  e.day = (int32_t)days_from_civil(y, m, d);
  e.all_day = start < 0;
  e.start_min = (int16_t)(start < 0 ? 0 : start);
  e.length = (uint16_t)len;
  e.repeat = rep;
  e.kind = kind;
  std::snprintf(e.title, sizeof(e.title), "%s", title);
  uint32_t id = g_h->panel.save_event(e);
  pump(60);
  return id;
}

// The top 70 rows of the screen, for a sheet of date strips.
static std::vector<uint8_t> g_strips;
static void strip_row() {
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(nullptr);
  for (int i = 0; i < 800 * 70; i++) {
    uint16_t v = g_fb[i].full;
    uint8_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
    g_strips.push_back((uint8_t)(r << 3 | r >> 2));
    g_strips.push_back((uint8_t)(g << 2 | g >> 4));
    g_strips.push_back((uint8_t)(b << 3 | b >> 2));
  }
}

// Types on the calendar's keyboard (letters and spaces), by tapping its keys.
// The middle of key row r (0 = q..p, 3 = ?123/space/Done), from the panel's own keyboard sizes, so a
// taller keyboard can't leave this typing on the wrong rows again (2026-12-10: 58 px keys from y 216).
static int key_row_y(int r) {
  using namespace ui::detail;
  return kKpTop + 8 + r * (kKeyH + kKeyGap) + kKeyH / 2;
}

static void type_keys(const char *s) {
  const char *rows[3] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
  const float x0[3] = {8, 48, 8 + 1.5f * 73.9f + 5};
  const int ys[3] = {key_row_y(0), key_row_y(1), key_row_y(2)};
  for (const char *s0 = s; *s; s++) {
    if (std::isupper((unsigned char)*s) && s != s0) tap(63, key_row_y(2), 60);  // shift (the first letter has it)
    if (*s == ' ') {
      tap(366, key_row_y(3), 60);
      continue;
    }
    for (int r = 0; r < 3; r++) {
      const char *p = std::strchr(rows[r], std::tolower((unsigned char)*s));
      if (p) tap((int)(x0[r] + (p - rows[r]) * 78.9f + 37), ys[r], 60);
    }
  }
}

// The note editor's keyboard is the calendar's: letters, and digits through the ?123 key (Mike, 2026-11-07).
static void type_note(const char *s) {
  for (; *s; s++) {
    if (std::isdigit((unsigned char)*s)) {
      tap(63, key_row_y(3), 60);  // ?123
      tap((int)(8 + ((*s - '1' + 10) % 10) * 78.9f + 37), key_row_y(0), 60);
      tap(63, key_row_y(3), 60);  // ABC
    } else {
      char one[2] = {*s, 0};
      type_keys(one);
    }
  }
}

// Taps the middle of the first shown label with this text, wherever it is (a sheet's button by name).
static bool tap_label_in(lv_obj_t *o, const char *text) {
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return false;
  if (lv_obj_check_type(o, &lv_label_class) && !std::strcmp(lv_label_get_text(o), text)) {
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    tap((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2);
    return true;
  }
  for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); i++)
    if (tap_label_in(lv_obj_get_child(o, i), text)) return true;
  return false;
}
static bool tap_label(const char *text) { return tap_label_in(lv_layer_top(), text) || tap_label_in(lv_scr_act(), text); }

namespace ui { namespace detail { extern Sheet g_sheet; } }  // to see which sheet a touch opened
static int g_fails = 0;
static void check(bool ok, const char *what) {
  std::printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
  if (!ok) g_fails++;
}

// ---- The upstairs screen picture for the phone (Mike, 2026-12-15) ----
// The whole path on the PC: the main screen drawn off-screen through the platform's screen_rows, packed
// with TQ65 into parts the way the controller packs them (a payload space of `chunks` x 237 bytes, the
// codes after kShotLineMax + the part head, a part ending at the first row that doesn't fit), each part
// written to sim/out/shot/<scenario>/ as the payload the Pi gets (shot-R-K.tq: TCFILE1 line and body).
// Then the files are read back, checked (line, CRC, head) and decoded, and the picture must equal the
// main screen as the simulator draws it (with any sheet hidden), pixel for pixel. screen.rgb and
// decoded.rgb (800 x 480 RGB888, tools/raw2png.py) are written beside the parts.
struct ShotRun {
  int parts = 0;
  long bytes = 0;
  double ms = 0;          // in screen_rows
  uint8_t flags = 0;      // OR of every part's flags
  std::vector<size_t> sizes;
};
static bool shot_take_row(void *ctx, int, const uint16_t *px) {
  Tq65Enc *e = static_cast<Tq65Enc *>(ctx);
  if (!e->room()) return false;
  e->feed_row(px);
  return true;
}
static void write_rgb888(const std::string &path, const uint16_t *px) {
  FILE *f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  for (int i = 0; i < 800 * 480; i++) {
    uint16_t v = px[i];
    uint8_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
    uint8_t rgb[3] = {(uint8_t)(r << 3 | r >> 2), (uint8_t)(g << 2 | g >> 4), (uint8_t)(b << 3 | b >> 2)};
    std::fwrite(rgb, 1, 3, f);
  }
  std::fclose(f);
}
// The parts, as the controller would send them, into dir. False if screen_rows failed or too many parts.
static bool shot_parts(const std::string &dir, uint16_t id, int chunks, ShotRun &run) {
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  const size_t cap = (size_t)chunks * kVoiceChunkBytes;
  std::vector<uint8_t> area(cap);
  static uint16_t band[800 * 16], prev[800];
  int y = 0;
  for (int k = 1; y < kShotH; k++) {
    if (k > kShotMaxParts) return false;
    Tq65Enc enc;
    enc.begin(area.data() + kShotLineMax + kShotPartHead, cap - kShotLineMax - kShotPartHead, kShotW, prev);
    const int y0 = y;
    uint8_t flags = 0;
    for (;;) {
      const int want = kShotH - y < 16 ? kShotH - y : 16;
      const auto t0 = std::chrono::steady_clock::now();
      const int got = g_h->host.screen_rows(y, want, band, 16, shot_take_row, &enc, flags);
      run.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      if (got < 0) return false;
      y += got;
      if (got < want || y >= kShotH) break;
    }
    if (y == y0) return false;  // not even one row fits a part
    if (y >= kShotH) flags |= kShotLast;
    ShotPart p = {(uint16_t)kShotW, (uint16_t)kShotH, (uint16_t)y0, (uint16_t)(y - y0), id, (uint8_t)k, flags};
    const size_t len = shot_payload_finish(area.data(), cap, p, enc.used());
    if (!len) return false;
    char name[kFileNameMax + 1];
    shot_part_name(name, sizeof(name), id, k);
    FILE *f = std::fopen((dir + "/" + name).c_str(), "wb");
    if (!f) return false;
    std::fwrite(area.data(), 1, len, f);
    std::fclose(f);
    run.parts = k;
    run.bytes += (long)len;
    run.flags |= flags;
    run.sizes.push_back(len);
  }
  return true;
}
// Reads the parts back as the Pi would and decodes them into pic (800 x 480). False on any fault.
static bool shot_decode(const std::string &dir, uint16_t id, int parts, uint16_t *pic) {
  int next = 0;
  for (int k = 1; k <= parts; k++) {
    char name[kFileNameMax + 1];
    shot_part_name(name, sizeof(name), id, k);
    FILE *f = std::fopen((dir + "/" + name).c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> d;
    for (int c; (c = std::fgetc(f)) != EOF;) d.push_back((uint8_t)c);
    std::fclose(f);
    size_t nl = 0;
    while (nl < d.size() && d[nl] != '\n') nl++;
    if (nl >= d.size()) return false;
    char fname[64];
    unsigned long blen = 0;
    char crc_hex[16];
    std::string line(d.begin(), d.begin() + (long)nl);
    if (std::sscanf(line.c_str(), "TCFILE1 %63s %lu %15s", fname, &blen, crc_hex) != 3) return false;
    const uint8_t *body = d.data() + nl + 1;
    if (std::strcmp(fname, name) || blen != d.size() - nl - 1 || blen < kShotPartHead) return false;
    char want_crc[16];
    std::snprintf(want_crc, sizeof(want_crc), "%08lx", (unsigned long)crc32_ieee(body, blen));
    if (std::strcmp(crc_hex, want_crc)) return false;
    const auto u16 = [body](int o) { return (int)(body[o] | body[o + 1] << 8); };
    const int y0 = u16(8), rows = u16(10);
    const bool last = body[15] & kShotLast;
    if (body[0] != 'T' || body[1] != 'Q' || body[2] != 1 || body[3] != 1 || u16(4) != kShotW || u16(6) != kShotH ||
        u16(12) != id || body[14] != k || y0 != next || rows < 1 || y0 + rows > kShotH || last != (k == parts))
      return false;
    if (!tq65_decode(body + kShotPartHead, blen - kShotPartHead, kShotW, (uint16_t)rows, pic + (size_t)y0 * kShotW))
      return false;
    next = y0 + rows;
  }
  return next == kShotH;
}
// The main screen as the simulator's own redraw shows it, the sheet hidden; then everything back.
static void main_screen_now(uint16_t *out) {
  lv_obj_t *sh = ui::detail::g_sheet_root;
  const bool hide = sh && !lv_obj_has_flag(sh, LV_OBJ_FLAG_HIDDEN);
  if (hide) lv_obj_add_flag(sh, LV_OBJ_FLAG_HIDDEN);
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(nullptr);
  for (int i = 0; i < 800 * 480; i++) out[i] = g_fb[i].full;
  if (hide) lv_obj_clear_flag(sh, LV_OBJ_FLAG_HIDDEN);
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(nullptr);
}
// One scenario: the picture in parts, the panel's own picture untouched, and the parts decoding to the
// main screen exactly. sheet: a sheet is open (left out, flag bit1).
static void shot_check(const char *scenario, uint16_t id, int chunks, bool sheet) {
  const std::string dir = g_out + "/shot/" + scenario;
  static uint16_t before[800 * 480], want[800 * 480], got[800 * 480];
  lv_refr_now(nullptr);  // whatever was waiting goes to the screen first
  for (int i = 0; i < 800 * 480; i++) before[i] = g_fb[i].full;
  lv_disp_t *d = lv_disp_get_default();
  const uint16_t inv_before = d->inv_p;
  const bool paused_before = d->refr_timer->paused;
  ShotRun run;
  const bool made = shot_parts(dir, id, chunks, run);
  long changed = 0;
  for (int i = 0; i < 800 * 480; i++) changed += before[i] != g_fb[i].full;
  check(made, "the picture drawn off-screen and packed into parts");
  check(changed == 0 && d->inv_p == inv_before && (bool)d->refr_timer->paused == paused_before,
        "the screen itself untouched (no pixel, no redraw mark, the redraw timer as it was)");
  check(((run.flags & kShotSheet) != 0) == sheet, sheet ? "flag bit1: a sheet was open and left out" : "no sheet flag");
  check(!sheet || (ui::detail::g_sheet_root && !lv_obj_has_flag(ui::detail::g_sheet_root, LV_OBJ_FLAG_HIDDEN)),
        "the sheet still showing afterwards");
  main_screen_now(want);
  const bool decoded = made && shot_decode(dir, id, run.parts, got);
  long diff = 0;
  for (int i = 0; i < 800 * 480 && decoded; i++) diff += got[i] != want[i];
  check(decoded, "the parts read back: TCFILE1 lines, CRCs, heads in order, TQ65 decodes");
  check(decoded && diff == 0, "the picture equals the main screen pixel for pixel");
  if (sheet) {
    long shown = 0;  // the screen as it shows, sheet and all, is not the picture
    for (int i = 0; i < 800 * 480 && decoded; i++) shown += got[i] != before[i];
    check(decoded && shown > 800 * 480 / 4, "and not the sheet the screen shows");
  }
  write_rgb888(dir + "/screen.rgb", want);
  if (decoded) write_rgb888(dir + "/decoded.rgb", got);
  std::string sizes;
  for (size_t s : run.sizes) sizes += (sizes.empty() ? "" : ", ") + std::to_string(s);
  std::printf("  shot %s: %d part%s (%s bytes), %ld in all, %.1f ms in screen_rows on this PC, flags 0x%02x\n", scenario,
              run.parts, run.parts == 1 ? "" : "s", sizes.c_str(), run.bytes, run.ms, run.flags);
}

static uint32_t event_named(const char *title, bool repeating = false) {
  const EventStore &s = g_h->panel.events();
  for (int i = 0; i < s.count(); i++)
    if (!std::strcmp(s.at(i).title, title) && s.at(i).repeats() == repeating && !s.at(i).deleted) return s.at(i).id;
  return 0;
}

// The status word and temperature fonts hold only the characters those labels can show (2026-11-01,
// tools/make_fonts.sh). Every status word, NO SIGNAL and every temperature character must be there.
static int check_trimmed_fonts() {
  int missing = 0;
  auto has = [&](const lv_font_t *f, uint32_t c, const char *what) {
    lv_font_glyph_dsc_t g;
    if (!lv_font_get_glyph_dsc(f, &g, c, 0)) {
      std::printf("  MISSING: U+%04X in %s\n", (unsigned)c, what);
      missing++;
    }
  };
  std::vector<std::string> words = {"NO SIGNAL"};
  for (int s = 0; s <= (int)Status::Away; s++) words.push_back(status_word((Status)s));
  for (const std::string &w : words)
    for (char c : w) {
      has(&font_jost_800_64, (uint8_t)c, "font_jost_800_64");
      has(&font_jost_800_54, (uint8_t)c, "font_jost_800_54");
    }
  for (uint32_t c : {0x30u, 0x31u, 0x32u, 0x33u, 0x34u, 0x35u, 0x36u, 0x37u, 0x38u, 0x39u, 0x2Du, 0x46u, 0xB0u}) {
    has(&font_jost_800_50, c, "font_jost_800_50");
    has(&font_jost_800_36, c, "font_jost_800_36");
  }
  return missing;
}

// The upstairs screen picture for the phone (Mike, 2026-12-15): the screensaver off (the simulator
// never runs it), a sheet open, the doorbell banner up, and parts as small as the 64-chunk fallback.
static void shot_scenarios(const Setup &base) {
  std::printf("screen picture (TCOMM_SIM_SHOT, sim/out/shot):\n");
  Setup s = base;
  s.me = Floor::Upstairs;
  s.peer = Status::Open;
  start(s);
  g_h->app.set_note("Back by 6", 4 * 3600);
  pump(400);
  shot_check("main", 101, kVoiceMaxChunks, false);
  shot_check("main_64_chunks", 102, 64, false);
  start(s);
  ui::open_sheet(ui::Sheet::Settings);
  pump(400);
  shot_check("settings_open", 103, kVoiceMaxChunks, true);
  start(s);
  g_h->demo.peer_ring();
  pump(500);
  shot_check("doorbell_banner", 104, kVoiceMaxChunks, false);
  std::printf("screen picture: %d failed\n", g_fails);
}

int main(int argc, char **argv) {
  g_out = argc > 1 ? argv[1] : ".";
  lv_init();
  std::printf("trimmed fonts: %d missing\n", check_trimmed_fonts());
  static lv_disp_draw_buf_t buf;
  lv_disp_draw_buf_init(&buf, g_draw, nullptr, 800 * 480);
  static lv_disp_drv_t drv;
  lv_disp_drv_init(&drv);
  drv.hor_res = 800;
  drv.ver_res = 480;
  drv.flush_cb = flush;
  drv.draw_buf = &buf;
  drv.full_refresh = 1;
  lv_disp_drv_register(&drv);
  static lv_indev_drv_t idrv;
  lv_indev_drv_init(&idrv);
  idrv.type = LV_INDEV_TYPE_POINTER;
  idrv.read_cb = touch_read;
  lv_indev_drv_register(&idrv);
  g_h.reset(new Harness());
  static uint8_t scratch[32 * 1024];  // the same size the panel gives it: every screen goes through strips
  ui::set_art_scratch(scratch, sizeof(scratch));
  ui::init(g_proxy);

  const int32_t EDT = -4 * 3600, EST = -5 * 3600;
  // The six boards. Times, statuses, readings and forecasts are the boards' sample data.
  Setup p1{0, at(2026, 10, 12, 23, 26, EDT), EDT, Floor::Downstairs, Status::Private, at(2026, 10, 12, 23, 5, EDT),
           Status::Sleeping, at(2026, 10, 12, 22, 15, EDT), 650, 510, 690, 440, Dog::None, 480, 71, Forecast::Moon,
           "Clear, cooler"};
  Setup p2{1, at(2026, 10, 13, 6, 20, EDT), EDT, Floor::Downstairs, Status::Open, at(2026, 10, 13, 6, 5, EDT),
           Status::Sleeping, at(2026, 10, 12, 22, 40, EDT), 640, 520, 680, 430, Dog::Copper, 440, 80, Forecast::CloudSun,
           "Fair, mild"};
  Setup p3{2, at(2026, 12, 25, 9, 0, EST), EST, Floor::Downstairs, Status::Busy, at(2026, 12, 25, 8, 45, EST),
           Status::Open, at(2026, 12, 25, 7, 10, EST), 660, 380, 700, 310, Dog::None, 310, 78, Forecast::Snow,
           "Snow likely"};  // Christmas: the date strip's "Merry Christmas" comes from the holiday table
  Setup p4{3, at(2026, 10, 12, 12, 30, EDT), EDT, Floor::Downstairs, Status::Busy, at(2026, 10, 12, 12, 5, EDT),
           Status::Away, at(2026, 10, 12, 11, 50, EDT), 670, 470, 720, 400, Dog::Copper, 630, 52, Forecast::Rain,
           "Rain likely"};
  Setup p5{4, at(2026, 10, 12, 18, 10, EDT), EDT, Floor::Downstairs, Status::Open, at(2026, 10, 12, 16, 10, EDT),
           Status::Private, at(2026, 10, 12, 17, 30, EDT), 680, 460, 730, 410, Dog::None, 590, 58, Forecast::Sun,
           "Settled, fine"};
  Setup p6{5, at(2026, 10, 12, 19, 25, EDT), EDT, Floor::Downstairs, Status::Open, at(2026, 10, 12, 18, 40, EDT),
           Status::Busy, at(2026, 10, 12, 18, 55, EDT), 650, 480, 700, 420, Dog::Copper, 540, 63, Forecast::CloudSun,
           "Showery, bright"};

  // Mike's real answers (2026-12-10): TCOMM_SIM_COMFORT=<a copy of comfort.csv> draws the chart from
  // them, ALL and each part of the day, into the output folder, and stops there.
  if (const char *path = std::getenv("TCOMM_SIM_COMFORT")) {
    FILE *fp = std::fopen(path, "rb");
    if (!fp) { std::printf("can't open %s\n", path); return 1; }
    std::vector<uint8_t> data;
    for (int c; (c = std::fgetc(fp)) != EOF;) data.push_back((uint8_t)c);
    std::fclose(fp);
    uint32_t lines = 0;
    for (uint8_t c : data) lines += c == '\n';
    Setup real = p4;
    real.now = at(2026, 12, 10, 12, 0, EST);
    real.off = EST;
    real.my_t = 688;   // downstairs at 10 AM today, from the Pi's room log
    real.my_h = 451;
    start(real);
    g_h->host.files.files["comfort.csv"] = data;
    g_h->panel.set_comfort_count(lines ? lines - 1 : 0);
    const char *names[5] = {"real_chart_all", "real_chart_night", "real_chart_morning", "real_chart_midday", "real_chart_evening"};
    ui::open_sheet(ui::Sheet::Chart);
    chart_settle(true);
    capture(names[0]);
    for (int i = 1; i < 5; i++) {
      tap(chart_chip_x(i), 37);
      chart_settle();
      capture(names[i]);
    }
    std::printf("real comfort chart: %u answers drawn\n", lines ? lines - 1 : 0);
    return 0;
  }
  // TCOMM_SIM_SHOT=1: only the screen picture's checks (they also run at the end of a full run).
  if (std::getenv("TCOMM_SIM_SHOT")) {
    shot_scenarios(p4);
    return g_fails ? 1 : 0;
  }

  // The kitchen light's button and the narrower doorbell upstairs (Mike, 2026-12-27).
  // TCOMM_SIM_LIGHT=1: only these.
  auto light_scenarios = [&]() {
    Setup u = p4;
    u.me = Floor::Upstairs;
    start(u); capture("97_light_button_day");
    for (int i = 0; i < 4; i++) {  // on, off and no power, in each palette
      static const Setup *const kLooks[] = {&p4, &p5, &p1, &p6};
      Setup s = *kLooks[i];
      s.me = Floor::Upstairs;
      start(s);
      g_h->demo.gateway_lights("210"); pump(300);
      capture(i == 0 ? "light_looks_day" : i == 1 ? "light_looks_golden" : i == 2 ? "light_looks_night" : "light_looks_dusk");
    }
    start(u);
    g_touch = {751, 420}; g_pressed = true; pump(200); capture("98_light_button_pressed");
    g_pressed = false; pump(300);
    // A hold opens the colors (Mike, 2026-12-28), and the light itself isn't touched by it.
    namespace D = ui::detail;
    check(D::g_sheet == ui::Sheet::None, "a short tap on the light opens no menu");
    long_press(751, 420, 900, 400);
    check(D::g_sheet == ui::Sheet::Light, "a hold on the light opens its colors");
    capture("light_menu_day");
    tap(8 + 60 + 2 * 80 + 40, 74 + 62 + 28 + 2 * 63 + 30);  // Red, 60 percent
    pump(300);
    check(D::g_sheet == ui::Sheet::Light, "Red 60 picked, the menu stays");
    capture("light_menu_picked");
    tap(716, 74 + 30);
    pump(300);
    check(D::g_sheet == ui::Sheet::None, "Done closes the light menu");
    // The front patio's and the carport's buttons to its left (Mike, 2026-12-28).
    for (int x : {663, 575}) {
      const bool patio = x == 663;
      g_touch = {(lv_coord_t)x, 420}; g_pressed = true; pump(200); capture(patio ? "light_patio_pressed" : "light_carport_pressed");
      g_pressed = false; pump(300);
      check(D::g_sheet == ui::Sheet::None, "a short tap on it opens no menu");
      long_press(x, 420, 900, 400);
      check(D::g_sheet == ui::Sheet::Light, "a hold on it opens its colors");
      capture(patio ? "light_patio_menu" : "light_carport_menu");
      tap(716, 74 + 30);
      pump(300);
    }
    g_touch = {660, 320}; g_pressed = true; pump(200); capture("light_bell_pressed");
    g_pressed = false; pump(300);
    Setup uo = u;
    uo.peer = Status::Open;
    start(uo); g_h->panel.tap_bell(); pump(300); capture("light_bell_delivered");
    const struct { Status st; Sub sub; const char *name; } kWords[] = {
        {Status::Private, Sub::None, "light_words_do_not_disturb"}, {Status::Busy, Sub::PreferNo, "light_words_only_if_needed"},
        {Status::Open, Sub::Free, "light_words_come_on_in"}, {Status::Open, Sub::Quiet, "light_words_come_in_quietly"}};
    for (const auto &k : kWords) {
      Setup s = u;
      s.peer = k.st;
      start(s);
      if (k.sub != Sub::None) g_h->demo.peer().choose_sub(k.sub);
      pump(600);
      capture(k.name);
    }
    // A phrase with a line under it, and the longest line.
    Setup o = u;
    o.peer = Status::Busy;
    start(o); g_h->demo.peer().choose_sub(Sub::PreferNo); pump(600);
    g_h->panel.tap_bell(); pump(300); capture("light_words_and_delivered");
    start(uo); g_h->demo.peer_ring(); pump(130000); capture("light_bell_missed");
    Setup n = p1;
    n.me = Floor::Upstairs;
    start(n); capture("99_light_button_night");
    ui::open_sheet(ui::Sheet::Light); pump(300); capture("light_menu_night");
    pump(31000);
    check(ui::detail::g_sheet == ui::Sheet::None, "the light menu closes by itself");
    Setup g = p5;
    g.me = Floor::Upstairs;
    start(g); capture("light_button_golden");
    start(p4); capture("light_downstairs_unchanged");
  };
  if (std::getenv("TCOMM_SIM_LIGHT")) {
    light_scenarios();
    return 0;
  }

  start(p1); capture("01_p1_night");
  start(p2); capture("02_p2_dawn");
  start(p3); capture("03_p3_morning_christmas");
  start(p4); capture("04_p4_midday");
  start(p5); capture("05_p5_golden");

  // P6: upstairs went quiet at 7:08 PM; at 7:25 this panel sends something, gets no ACK: NO SIGNAL.
  {
    Setup s = p6;
    s.now = at(2026, 10, 12, 19, 8, EDT);
    start(s);
    g_h->demo.peer_toggle_unplugged();
    g_h->host.w.utc = at(2026, 10, 12, 19, 25, EDT);
    g_h->panel.on_local_reading(true, 670, 480);  // a 2 F move to the board's 67 F: sends READING, which fails
    pump(2200);
    capture("06_p6_dusk_no_signal");
  }

  start(p4); ui::open_sheet(ui::Sheet::Status); pump(400); capture("07_status_sheet_day");
  start(p4); ui::open_sheet(ui::Sheet::Timer, Status::Private); pump(300); capture("08_timer_sheet_day");
  start(p4); g_h->panel.choose_status(Status::Away); pump(400); capture("09_status_changed");
  // Mike, 2026-11-26: a Private floor's bell is off (its DOORBELL reads DO NOT DISTURB), and a Private
  // panel shows no banner; the ring shots use an Open floor instead of the boards' Private one.
  Setup p5_open = p5;
  p5_open.peer = Status::Open;
  Setup p1_open = p1;
  p1_open.mine = Status::Open;
  start(p5_open); g_h->panel.tap_bell(); pump(300); capture("10_doorbell_delivered");
  start(p5_open); g_h->panel.tap_bell(); pump(3500); capture("11_doorbell_come_on");
  start(p4); g_h->demo.peer_ring(); pump(500); capture("12_banner_day");
  start(p1_open); g_h->demo.peer_ring(); pump(500); capture("13_banner_night");
  {
    Setup s = p4;
    s.mine = Status::Away;
    start(s);
    g_h->demo.peer_ring();
    pump(400);
    g_h->panel.choose_status(Status::Open);
    pump(400);
    capture("14_missed_while_away");
  }
  {
    Setup s = p5;
    start(s);
    g_h->demo.gateway_toggle_lucy();  // LucyGate says Lucy is out; this downstairs panel can't tap
    pump(600);
    capture("15_lucy_out_downstairs");
  }
  start(p4); ui::open_sheet(ui::Sheet::Settings); pump(300); capture("16_settings_day");
  start(p1); ui::open_sheet(ui::Sheet::Settings); pump(300); capture("17_settings_night");
  start(p4); ui::open_sheet(ui::Sheet::Test); pump(300); capture("18_test_panel");
  start(p1); ui::open_sheet(ui::Sheet::CleanScreen); pump(300); capture("19_clean_screen");
  start(p1); ui::open_sheet(ui::Sheet::Status); pump(400); capture("20_status_sheet_night");
  start(p1); ui::open_sheet(ui::Sheet::Timer, Status::Sleeping); pump(300); capture("21_timer_sheet_night");
  {
    Setup s = p4;
    s.now = 0;  // both panels lost power and there's no coin cell
    start(s);
    capture("22_clock_not_set");
  }
  {
    Setup s = p4;
    s.me = Floor::Upstairs;
    s.mine = Status::Open;
    s.peer = Status::Busy;
    start(s);
    g_h->panel.start_timer(Status::Private, 3600, Status::Busy);
    pump(6000);
    capture("23_upstairs_unit_timer");
  }
  {
    start(p5_open);
    g_h->demo.peer_toggle_unplugged();
    g_h->panel.tap_bell();
    pump(2000);
    capture("24_couldnt_reach");
  }
  start(p4); ui::open_sheet(ui::Sheet::TimeDate); pump(300); capture("25_time_and_date");
  start(p2); ui::open_sheet(ui::Sheet::Status); pump(400); capture("26_status_sheet_evening");
  // The ringtone list: the top with none chosen, then the nature ones with Chickadee chosen.
  start(p4); ui::open_sheet(ui::Sheet::Ringtone); pump(300); capture("27_ringtones");
  {
    start(p4);
    Settings st = g_h->panel.settings();
    st.ringtone = 7;
    g_h->panel.apply_settings(st);
    ui::open_sheet(ui::Sheet::Ringtone);
    ui::scroll_sheet(380);
    pump(300);
    capture("28_ringtones_nature");
  }
  start(p1); ui::open_sheet(ui::Sheet::Ringtone); ui::scroll_sheet(800); pump(300); capture("29_ringtones_night");
  // Settings > SCREENSAVER (Mike, 2026-11-05): 10 minutes to begin with; by night, 2 hours 5 minutes.
  start(p4); ui::open_sheet(ui::Sheet::Screensaver); pump(300); capture("47_screensaver_wait");
  {
    start(p1);
    Settings st = g_h->panel.settings();
    st.screensaver_min = 125;
    g_h->panel.apply_settings(st);
    ui::open_sheet(ui::Sheet::Screensaver);
    pump(300);
    capture("48_screensaver_wait_night");
  }
  // The comfort survey (Mike, 2026-11-06), downstairs only: by day, and by night.
  start(p4); ui::open_sheet(ui::Sheet::Comfort); pump(400); capture("49_comfort_survey_day");
  start(p1); ui::open_sheet(ui::Sheet::Comfort); pump(400); capture("50_comfort_survey_night");

  // Heat and cooling arrows (Mike, 2026-11-06, stage 2): the survey after TOO WARM (mild cooling
  // picked) and MUCH TOO COLD (urgent heat picked), then the arrows on the UPSTAIRS tile.
  start(p4); ui::open_sheet(ui::Sheet::Comfort); pump(400); tap(131, 185); pump(400); capture("51_survey_too_warm");
  start(p4); ui::open_sheet(ui::Sheet::Comfort); pump(400); tap(131, 419); pump(400); capture("52_survey_much_too_cold");
  start(p4); put_arrows({Ask::MildCool}); pump(300); capture("53_downstairs_one_arrow");
  start(p4); put_arrows({}, true); pump(300); capture("54_downstairs_action_taken");
  Setup upn = p4;
  upn.me = Floor::Upstairs;
  start(upn); put_arrows({Ask::MildHeat}); pump(300); capture("55_upstairs_mild_heat");
  start(upn); put_arrows({Ask::UrgentHeat}); pump(300); wait_lit(); pump(40); capture("56_upstairs_urgent_heat");
  start(upn); put_arrows({Ask::MildHeat, Ask::MildHeat, Ask::UrgentHeat}); pump(300); wait_lit(); pump(40);
  capture("57_upstairs_three_arrows");
  upn = p1;
  upn.me = Floor::Upstairs;
  start(upn); put_arrows({Ask::UrgentCool}); pump(300); wait_lit(); pump(40); capture("58_upstairs_urgent_cooling_night");

  // The comfort chart (Mike, 2026-11-06, stage 3): every answer as a dot, by chosen part of the day,
  // a dot picked for removal (downstairs) or just shown (upstairs), and by night.
  {
    // Since the zoom (Mike, 2026-11-18) the chart opens whole and holds for a second: 59, 61, 62 and
    // 63 are taken in that second, so they still show the whole chart. 60 waits for the glide to the
    // morning's dots to finish.
    start(p4); seed_comfort(); ui::open_sheet(ui::Sheet::Chart); pump(500); capture("59_chart_all_answers");
    tap(518, 37); chart_settle(); capture("60_chart_mornings_only");
    int k = lone_seed(30);
    start(p4); seed_comfort(); ui::open_sheet(ui::Sheet::Chart); pump(500);
    tap(seed_xy(k).x, seed_xy(k).y); pump(300); capture("61_chart_remove_callout");
    Setup upc = p4;
    upc.me = Floor::Upstairs;
    start(upc); seed_comfort(); ui::open_sheet(ui::Sheet::Chart); pump(500);
    tap(seed_xy(k).x, seed_xy(k).y); pump(300); capture("62_chart_upstairs");
    start(p1); seed_comfort(); ui::open_sheet(ui::Sheet::Chart); pump(500); capture("63_chart_night");

    // The zoom (Mike, 2026-11-18): a tight group of dots, as a real house gives. First what each
    // frame of the glide costs: every pixel LVGL redraws in one 20 ms step of the clock here is
    // one frame on the panel, which draws about 1.3 pixels a microsecond. The simulator normally
    // redraws the whole screen every time; for this count it redraws only what was marked, as the
    // panel does.
    const auto seed_tight = [] { seed_comfort(90, 67.0f, 74.0f, 0.38f, 0.56f); };
    {
      start(p4); seed_tight(); ui::open_sheet(ui::Sheet::Chart); pump(200);
      lv_disp_get_default()->driver->full_refresh = 0;
      for (int i = 0; i < 100 && chart_phase() == 1; i++) pump(20);
      long lo = 0, hi = 0, sum = 0;
      int frames = 0;
      for (int i = 0; i < 150 && chart_phase() == 2; i++) {
        g_flush_px = 0;
        pump(20);
        if (!g_flush_px) continue;
        if (!frames || g_flush_px < lo) lo = g_flush_px;
        if (g_flush_px > hi) hi = g_flush_px;
        sum += g_flush_px;
        frames++;
      }
      std::printf("chart zoom: %d frames here, pixels redrawn per frame %ld to %ld (mean %ld): about %.1f a second on the panel\n",
                  frames, lo, hi, frames ? sum / frames : 0, frames ? 1.3e6 / ((double)sum / frames) : 0.0);
      pump(200);
      int k = lone_seed(30, true);
      g_flush_px = 0;
      tap(seed_xy_now(k).x, seed_xy_now(k).y);
      std::printf("chart pick: %ld pixels redrawn\n", g_flush_px);
      tap(700, 440);  // closes the card
      pump(200);
      g_flush_px = 0;
      tap(chart_chip_x(2), 37, 60);
      std::printf("chart chip: %ld pixels redrawn in its first frames\n", g_flush_px);
      // Marking only parts of the card must leave nothing stale: at moments all through an open, a
      // zoom, a chip, a pick and a removal, the screen is the same as a fresh drawing of it all.
      std::printf("comfort chart partial redraws:\n");
      start(p4); seed_tight(); ui::open_sheet(ui::Sheet::Chart); pump(100);
      long stale = stale_pixels();
      for (int i = 0; i < 140; i++) {
        pump(20);
        if (i % 3 == 0) stale += stale_pixels();
      }
      check(chart_phase() == 0 && stale == 0, "nothing stale while it opens, holds and zooms");
      stale = 0;
      tap(chart_chip_x(1), 37, 20);
      for (int i = 0; i < 90; i++) {
        pump(20);
        if (i % 3 == 0) stale += stale_pixels();
      }
      check(chart_phase() == 0 && stale == 0, "nor while it glides to a chip's dots");
      tap(chart_chip_x(0), 37);
      chart_settle();
      k = lone_seed(30, true);
      lv_point_t at_k = seed_xy_now(k);
      tap(at_k.x, at_k.y);
      stale = stale_pixels();
      tap(700, 440);  // closes the card
      stale += stale_pixels();
      tap(at_k.x, at_k.y);
      tap(at_k.x + 147, at_k.y - 5, 20);  // REMOVE
      for (int i = 0; i < 90; i++) {
        pump(20);
        if (i % 3 == 0) stale += stale_pixels();
      }
      check(g_seed[k].n && stale == 0, "nor when a dot is picked, let go, and removed");
      lv_disp_get_default()->driver->full_refresh = 1;
    }
    // The instant it opens (the whole chart), three moments of the glide, and where it ends.
    start(p4); seed_tight(); ui::open_sheet(ui::Sheet::Chart); pump(100); capture("88_chart_zoom_opens");
    for (int i = 0; i < 100 && chart_phase() == 1; i++) pump(20);
    pump((int)kChartZoomMs / 4); capture("89_chart_zoom_one_quarter");
    pump((int)kChartZoomMs / 4); capture("90_chart_zoom_half");
    pump((int)kChartZoomMs / 4); capture("91_chart_zoom_three_quarters");
    chart_settle(); capture("92_chart_zoomed");
    // A chip chosen: the view glides to that part of the day's dots.
    tap(chart_chip_x(4), 37); chart_settle(); capture("93_chart_zoomed_evenings");
    // A dot picked in the zoomed view.
    start(p4); seed_tight(); ui::open_sheet(ui::Sheet::Chart); chart_settle(true);
    k = lone_seed(30, true);
    tap(seed_xy_now(k).x, seed_xy_now(k).y); pump(300); capture("94_chart_zoomed_callout");
    // One answer only: the view stops at its closest (6 F across, 24 gr/lb up).
    start(p4); seed_comfort(1, 71.0f, 71.0f, 0.47f, 0.47f); ui::open_sheet(ui::Sheet::Chart); chart_settle(true);
    capture("95_chart_one_dot");
    // And by night.
    start(p1); seed_tight(); ui::open_sheet(ui::Sheet::Chart); chart_settle(true); capture("96_chart_zoomed_night");
    // Settings > Update over Wi-Fi asks which panels (Mike, 2026-11-07).
    start(p4); ui::open_sheet(ui::Sheet::Settings); pump(400);
    drag_up(200, 400, 150);
    tap(600, 330);  // the UPDATE OVER WI-FI tile
    capture("64_update_both_choice");
    tap(400, 351);  // Cancel
    check(g_proxy.n_this == 0 && g_proxy.n_both == 0, "Cancel starts no updater");
    tap(600, 330);
    tap(258, 253);  // THIS PANEL
    check(g_proxy.n_this == 1 && g_proxy.n_both == 0, "THIS PANEL starts this panel's updater only");
    start(p4); ui::open_sheet(ui::Sheet::Settings); pump(400);
    drag_up(200, 400, 150);
    tap(600, 330);
    tap(542, 253);  // BOTH PANELS
    check(g_proxy.n_this == 1 && g_proxy.n_both == 1, "BOTH PANELS calls start_updater_both");
    std::printf("update choice by touch: %d failed\n", g_fails);
  }

  // Both dogs out (Mike, 2026-10-25: it happens now).
  {
    Setup s = p4;
    s.dog = Dog::Both;
    start(s);
    capture("34_both_dogs_out");
  }

  // Mail for downstairs (Mike, 2026-10-26). Upstairs: the faint outline at the right end of the
  // DOWNSTAIRS line; tapped (by touch here), solid. Downstairs: nothing until mail is marked, then
  // solid, fading to the outline and back until the tenant taps it.
  {
    Setup s = p4;
    s.me = Floor::Upstairs;
    start(s);
    capture("35_mail_outline_upstairs");
    tap(12 + 362, 279 + 24);  // the badge's centre, on screen
    pump(300);
    capture("36_mail_marked_upstairs");
  }
  {
    Setup s = p4;  // downstairs
    start(s);
    g_h->demo.peer_tap_mail();  // upstairs marks it
    pump(160);
    capture("37_mail_new_downstairs");
    pump(1800);
    capture("38_mail_fading_downstairs");
  }
  {
    Setup s = p1;  // night
    s.me = Floor::Upstairs;
    start(s);
    capture("39_mail_outline_upstairs_night");
  }

  // "No mail" (Mike, 2026-11-18): a badge just left of the mail one, the envelope in a ring with a
  // slash. Upstairs: the faint outline beside the mail outline; tapped, red (a quiet notice: no sound,
  // and downstairs does not wake). Downstairs: nothing until marked, then red and steady until the
  // tenant taps it. Mail lit with the no-mail outline idle, and the longest status word (SLEEPING).
  {
    Setup s = p4;
    s.me = Floor::Upstairs;
    start(s);
    capture("82_nomail_idle_upstairs");
    tap(12 + 322, 279 + 24);  // the no-mail badge's centre, on screen
    pump(300);
    capture("83_nomail_red_upstairs");
  }
  {
    Setup s = p4;  // downstairs
    start(s);
    g_h->demo.peer_tap_nomail();  // upstairs marks it
    pump(300);
    capture("84_nomail_red_downstairs");
  }
  {
    Setup s = p4;
    s.me = Floor::Upstairs;
    start(s);
    tap(12 + 362, 279 + 24);  // the mail badge
    pump(300);
    capture("85_mail_lit_nomail_idle_upstairs");
  }
  {
    Setup s = p4;  // downstairs, SLEEPING: the longest word at 64 px
    s.mine = Status::Sleeping;
    start(s);
    g_h->demo.peer_tap_nomail();
    pump(300);
    capture("86_nomail_red_downstairs_sleeping");
  }
  {
    Setup s = p1;  // night, upstairs
    s.me = Floor::Upstairs;
    s.peer = Status::Sleeping;
    start(s);
    tap(12 + 322, 279 + 24);
    pump(300);
    capture("87_nomail_red_upstairs_night_sleeping");
  }

  // The doorbell (Mike, 2026-10-26): the bell shakes for 3 s on a ring sent or received, and an
  // incoming ring turns it red until it's answered, for 2 minutes at most.
  {
    start(p4);
    tap(538 + 125, 279 + 82);  // DOORBELL
    pump(240);
    capture("40_bell_shaking_sent");
    pump(4000);
    g_h->demo.peer_ring();
    pump(300);
    capture("41_bell_red_incoming");
    pump(62000);  // the banner has gone; the bell is still red
    capture("42_bell_red_after_banner");
  }

  // The date and time at 26 px, or smaller for a long date that would reach the scenery (Mike,
  // 2026-10-26: about 20 percent bigger).
  {
    Setup s = p4;
    s.now = at(2026, 9, 30, 12, 30, EDT);  // "Wednesday, Sept. 30", "12:30 PM"
    start(s);
    capture("46_strip_long_date");
  }

  // Settings rolls down from under the header like a scroll, the gear turning counterclockwise,
  // and back up, the gear turning clockwise (Mike, 2026-10-26).
  {
    start(p4);
    tap(760, 34, 0);  // the gear: the roll starts 100 ms after, and takes 520
    pump(260);
    capture("43_settings_unrolling");
    pump(800);
    capture("44_settings_open");
    tap(760, 34, 0);  // and up, in 420
    pump(100);
    capture("45_settings_rolling_up");
    pump(600);
    ui::AnimReport ar = ui::anim_report();
    if (ar.serial) std::printf("  %s: %d frames in %u ms (the simulator's clock: 20 ms steps)\n", ar.what, ar.frames, (unsigned)ar.ms);
  }

  // WeatherGate's Zambretti forecasts: its text wraps beside the icon (its longest, at a smaller
  // size, in four lines); at night the moon for the sun; danger cold hangs icicles over the top of
  // the screen; danger heat puts a bigger sun with pulsing rays in place of the icon. (Made-up
  // readings.)
  {
    Setup s = p4;
    s.out_t = 540, s.out_h = 88, s.out_code = Forecast::HeavyRain, s.phrase = "Rain at Times, Becoming Very Unsettled";
    start(s);
    capture("30_zambretti_heavy_rain");
  }
  {
    Setup s = p1;
    s.out_code = Forecast::Clearing, s.phrase = "Fairly Fine, Improving";
    start(s);
    capture("31_zambretti_clearing_night");
  }
  {
    Setup s = p3;
    s.now = at(2026, 12, 26, 9, 0, EST);  // the day after Christmas: no message on the strip
    s.out_t = 180, s.out_h = 70, s.out_code = Forecast::Snow, s.phrase = "Snow at Times, Worse Later";
    s.warn = kOutsideDangerCold;
    start(s);
    capture("32_danger_cold");
  }
  {
    Setup s = p5;
    s.out_t = 1010, s.out_h = 48, s.out_code = Forecast::Sun, s.phrase = "Settled Fine Weather";
    s.warn = kOutsideDangerHeat;
    start(s);
    capture("33_danger_heat");
  }

  // The calendar roll-down (boards V1 to V7) in the six lights, all on Monday, Oct. 12: the boards'
  // times and dogs, each view with its board's events, Thursday the 15th selected.
  {
    Setup cal[6] = {p1, p2, p3, p4, p5, p6};
    cal[1].now = at(2026, 10, 12, 6, 20, EDT);
    cal[2].now = at(2026, 10, 12, 9, 0, EDT), cal[2].off = EDT, cal[2].dog = Dog::None;
    cal[2].mine_since = cal[2].now - 900, cal[2].peer_since = cal[2].now - 7200;
    const char *names[6] = {"night", "dawn", "morning", "midday", "golden", "dusk"};
    const int32_t thu = (int32_t)days_from_civil(2026, 10, 15);
    char name[48];
    for (int i = 0; i < 6; i++) {
      start(cal[i]); load_events(kMonthFx); ui::show_calendar(ui::CalView::Month, thu); pump(300);
      std::snprintf(name, sizeof(name), "cal_month_%d_%s", i + 1, names[i]); capture(name);
      start(cal[i]); load_events(kWeekFx); ui::show_calendar(ui::CalView::Week, thu); pump(300);
      std::snprintf(name, sizeof(name), "cal_week_%d_%s", i + 1, names[i]); capture(name);
      start(cal[i]); load_events(kDayFx); ui::show_calendar(ui::CalView::Day, thu); pump(300);
      std::snprintf(name, sizeof(name), "cal_day_%d_%s", i + 1, names[i]); capture(name);
      start(cal[i]); load_events(kWeekFx); ui::show_calendar(ui::CalView::Edit, thu, event_named("Parcel pickup"));
      pump(300);
      std::snprintf(name, sizeof(name), "cal_edit_%d_%s", i + 1, names[i]); capture(name);
    }
    // The upstairs unit (V7): its add buttons and the editor's marker are the up caret.
    Setup up = p5;
    up.me = Floor::Upstairs;
    start(up); load_events(kMonthFx); ui::show_calendar(ui::CalView::Month, thu); pump(300); capture("cal_month_up_golden");
    start(up); load_events(kWeekFx); ui::show_calendar(ui::CalView::Edit, thu, event_named("Parcel pickup")); pump(300);
    capture("cal_edit_up_golden");
    // A new event takes the unit's floor with no prompt: the editor on each unit, then what a save keeps.
    for (int u = 0; u < 2; u++) {
      Setup s = p5;
      s.me = u ? Floor::Upstairs : Floor::Downstairs;
      start(s);
      ui::show_calendar(ui::CalView::Edit, thu);
      pump(300);
      capture(u ? "cal_new_up" : "cal_new_down");
      Event e;
      e.day = thu;
      std::snprintf(e.title, sizeof(e.title), "Test");
      uint32_t id = g_h->panel.save_event(e);
      const Event *got = g_h->panel.events().find(id);
      std::printf("  new event on the %s unit: %s\n", u ? "upstairs" : "downstairs",
                  got && got->floor == s.me ? "kept its floor" : "WRONG FLOOR");
    }
    ui::show_calendar(ui::CalView::Closed, 0);
  }

  // The calendar by touch: open, pick a day, add an event, a toast twice, delete and Undo, close
  // with the editor up, a change of light while it rolls, and the auto close.
  {
    std::printf("calendar by touch:\n");
    start(p5);
    load_events(kMonthFx);
    const EventStore &st = g_h->panel.events();
    tap(200, 34, 0);  // the date strip
    pump(160);
    capture("cal_t1_rolling");
    pump(400);
    capture("cal_t2_open");
    ui::AnimReport ar = ui::anim_report();
    if (ar.serial) std::printf("  %s: %d frames in %u ms (the simulator's clock: 20 ms steps)\n", ar.what, ar.frames, (unsigned)ar.ms);
    tap(22 + 2 * 108 + 60, 146 + 3 * 63 + 57);  // Tuesday the 20th, below its event: selected
    tap(22 + 2 * 108 + 14, 146 + 3 * 63 + 10);  // its numeral again: that day
    capture("cal_t3_day_20");
    tap(87, 400);  // ADD EVENT
    capture("cal_t4_new");
    tap(730, 90);  // Save with no title
    capture("cal_t5_no_title");
    pump(5500);    // the toast goes
    type_keys("Lunch with Al");
    capture("cal_t6_typed");
    tap(730, 90);  // Save
    uint32_t id = event_named("Lunch with Al");
    const Event *e = st.find(id);
    check(e && e->floor == Floor::Downstairs && e->day == (int32_t)days_from_civil(2026, 10, 20) && e->start_min == 9 * 60,
          "a new event: this unit's floor, the day picked, 9 AM");
    capture("cal_t7_saved");
    tap(400, 126 + 30 + 9 * 24 + 12 - 9 * 24 + 0);  // its block: 9 AM sits at the timeline's top
    capture("cal_t8_edit");
    // Layout B (2026-11-21): the editor opens typing, so Done first; Delete shows under the date row.
    tap(703, key_row_y(3));  // Done
    tap(95, 64 + 154 + 14);  // Delete event
    check(e && e->deleted, "Delete event deletes it");
    capture("cal_t9_deleted");
    tap(470, 442);  // Undo, on the toast
    check(e && !e->deleted, "Undo brings it back");
    pump(5500);
    tap(87, 400);  // ADD EVENT again, then Save with no title: a second toast
    tap(730, 90);
    pump(300);
    check(true, "a second toast after the first has gone");
    tap(200, 34, 600);  // the strip, with the editor up: closes
    capture("cal_t10_closed");
    // A change of light while it rolls down.
    tap(200, 34, 0);
    pump(100);
    g_h->panel.force_phase(5);
    pump(800);
    capture("cal_t11_dusk_after_roll");
    tap(200, 34, 600);
    capture("cal_t12_closed_again");
    // The auto close: 90 s without a touch.
    tap(200, 34, 600);
    g_awake = false;
    pump(91000);
    g_awake = true;
    pump(600);
    capture("cal_t13_auto_closed");
    // A change of light with the editor up and a title half typed: it stays.
    tap(200, 34, 600);
    tap(22 + 4 * 108 + 60, 146 + 2 * 63 + 8);  // Thursday the 15th, by its numeral (its lanes are full)
    tap(22 + 4 * 108 + 108 - 21, 146 + 2 * 63 + 15);  // its add button
    type_keys("Vet");
    g_h->panel.force_phase(0);
    pump(600);
    capture("cal_t14_night_draft_kept");
    tap(730, 90);  // Save
    check(event_named("Vet") != 0, "a light change while typing keeps the draft");
    std::printf("calendar by touch: %d failed\n", g_fails);
  }

  // A second run by touch (Mike, 2026-10-25): the time picker, the repeat menu, and one week of a
  // series changed on its own.
  {
    std::printf("pickers by touch:\n");
    start(p5);
    const EventStore &st = g_h->panel.events();
    tap(200, 34, 600);                          // open
    tap(22 + 2 * 108 + 60, 146 + 3 * 63 + 57);  // Tuesday the 20th
    tap(22 + 2 * 108 + 14, 146 + 3 * 63 + 10);  // its day
    tap(87, 400);                               // ADD EVENT
    type_keys("Piano");
    tap(365, 64 + 114 + 17);  // TIME (layout B: the date row at screen 178)
    capture("cal_p1_time_picker");
    tap(212, 221);  // the hour, up: 10
    tap(710, 121);  // Done
    tap(752, 64 + 114 + 17);  // the repeat button, the date row's right end
    tap(504, 219);  // Weekly
    capture("cal_p2_repeat_menu");
    tap(710, 121);  // Done
    capture("cal_p3_editor_weekly");
    tap(730, 90);   // Save
    uint32_t sid = event_named("Piano", true);
    const Event *ser = st.find(sid);
    check(ser && ser->repeat == Repeat::Weekly && ser->start_min == 10 * 60 && ser->day == (int32_t)days_from_civil(2026, 10, 20),
          "a weekly event at 10 AM from the pickers");
    for (int i = 0; i < 7; i++) tap(90, 100, 120);  // a week on
    capture("cal_p4_next_week");
    tap(400, 200);  // its 10 AM block
    tap(365, 64 + 114 + 17);  // TIME
    tap(212, 221);  // 11
    tap(710, 121);  // Done
    tap(730, 90);   // Save: asks
    capture("cal_p5_just_this_one");
    tap(283, 257);  // Just this one
    int32_t d27 = (int32_t)days_from_civil(2026, 10, 27);
    uint32_t one = event_named("Piano");
    check(ser && ser->skips(d27) && one && st.find(one)->day == d27 && st.find(one)->start_min == 11 * 60 && !st.find(one)->repeats(),
          "just this one: the series skips the 27th, an 11 AM event of its own takes its place");
    capture("cal_p6_after");
    std::printf("pickers by touch: %d failed\n", g_fails);
  }

  // The comfort survey by touch: INSIDE on the DOWNSTAIRS tile of the downstairs panel opens it; a
  // tap on TOO WARM closes it; a tap outside the column closes it; no other tile, nor the upstairs
  // panel, opens it.
  {
    std::printf("comfort survey by touch:\n");
    const auto open = [] { return ui::detail::g_sheet == ui::Sheet::Comfort; };
    start(p4);
    tap(462, 170);  // INSIDE on the UPSTAIRS tile, seen from downstairs
    check(!open(), "the upstairs tile's INSIDE does nothing on the downstairs panel");
    tap(462, 375);
    check(open(), "INSIDE on the DOWNSTAIRS tile opens the survey");
    capture("comfort_t1_open");
    tap(131, 185);  // TOO WARM
    check(open(), "TOO WARM keeps it open for the ask column");  // Mike, 2026-11-06: any non-JUST RIGHT answer asks upstairs
    tap(400, 30);  // outside the column and the card
    check(!open(), "a tap outside closes it");
    Setup up = p4;
    up.me = Floor::Upstairs;
    start(up);
    tap(462, 375);
    check(!open(), "INSIDE on the DOWNSTAIRS tile does nothing on the upstairs panel");
    tap(462, 170);
    check(!open(), "INSIDE on the upstairs panel's own tile does nothing");
    std::printf("comfort survey by touch: %d failed\n", g_fails);
  }

  // The comfort chart by touch: a long press on INSIDE opens it (both panels), a short tap still opens
  // the survey downstairs and nothing upstairs; MORNING picks a chip; a tap on a dot picks it; REMOVE
  // marks its line in comfort.csv and the dot goes; the X closes.
  {
    std::printf("comfort chart by touch:\n");
    const auto sheet = [] { return ui::detail::g_sheet; };
    const auto csv = [] {
      auto &f = g_h->host.files.files["comfort.csv"];
      return std::string(f.begin(), f.end());
    };
    const auto px = [](int x, int y) { lv_refr_now(nullptr); return g_fb[y * 800 + x].full; };
    start(p4);
    seed_comfort();
    tap(462, 375);
    check(sheet() == ui::Sheet::Comfort, "a short tap on INSIDE still opens the survey downstairs");
    tap(400, 30);
    long_press(462, 375);
    check(sheet() == ui::Sheet::Chart, "a long press on INSIDE opens the chart downstairs");
    // The zoom (Mike, 2026-11-18): the whole chart for a second, then a glide in to the dots; a tap
    // on the plot while it glides picks nothing.
    float cv[4];
    check(ui::detail::comfort_chart_peek(cv) == 1 && cv[0] == kChartTMin && cv[1] == kChartTMax && cv[2] == 0 && cv[3] == kChartGrMax,
          "the chart opens whole and holds");
    int held = 0;  // it opened part of the way through the long press
    for (; held < 2000 && chart_phase() == 1; held += 20) pump(20);
    check(held > 200 && held <= (int)kChartHoldMs && chart_phase() == 2, "then, a second after opening, it starts to zoom");
    pump(300);
    int mid = lone_seed(30, true);
    uint32_t kids = lv_obj_get_child_cnt(ui::detail::g_sheet_root);
    tap(seed_xy_now(mid).x, seed_xy_now(mid).y, 60);
    check(chart_phase() == 2 && lv_obj_get_child_cnt(ui::detail::g_sheet_root) == kids, "a tap on the plot while it zooms picks nothing");
    chart_settle();
    check(ui::detail::comfort_chart_peek(cv) == 0 && cv[1] - cv[0] < 26 && cv[1] - cv[0] > 20 && cv[0] > kChartTMin && cv[1] < kChartTMax &&
              cv[3] - cv[2] < 110,
          "and settles on the dots with half as much again around them");
    uint16_t before = px(518, 37);
    tap(518, 37);
    check(px(518, 37) != before, "MORNING takes the chosen chip");
    check(chart_phase() == 2, "and the view glides to the morning's dots at once");
    tap(357, 37);  // back to ALL
    chart_settle();
    int k = lone_seed(30, true);  // the dots are picked where the zoomed view has them
    lv_point_t d = seed_xy_now(k);
    uint16_t dot_before = px(d.x, d.y);
    tap(d.x, d.y);
    pump(300);
    uint16_t ring = px(d.x + 10, d.y);  // the gold ring round the dot: red high, green middling, blue low
    check(((ring >> 11) & 31) > 24 && ((ring >> 5) & 63) > 30 && (ring & 31) < 10, "a tap on a dot picks it with a gold ring");
    capture("chart_t1_picked");
    tap(d.x + 147, d.y - 5);  // REMOVE
    pump(300);
    char key[24];
    std::snprintf(key, sizeof(key), "\n%u,", (unsigned)g_seed[k].n);
    std::string text = csv();
    size_t at_line = text.find(key);
    std::string ln = at_line == std::string::npos ? "" : text.substr(at_line + 1, text.find('\n', at_line + 1) - at_line - 1);
    check(!ln.empty() && ln.back() != ',', "REMOVE fills the removed column in comfort.csv");
    check(text.find(key) != std::string::npos, "and the line is still in the file");
    capture("chart_t1_removed");
    check(px(d.x, d.y) != dot_before, "the dot goes at once");
    tap(756, 37);
    check(sheet() == ui::Sheet::None, "the X closes the chart");
    pump(400);
    long_press(462, 375);
    check(sheet() == ui::Sheet::Chart && ui::detail::comfort_chart_peek(cv) == 1 && cv[0] == kChartTMin && cv[1] == kChartTMax,
          "opened again, it starts over at the whole chart");
    chart_settle(true);
    check(ui::detail::comfort_chart_peek(cv) == 0 && cv[1] - cv[0] < 29, "and zooms again");
    tap(756, 37);
    Setup up = p4;
    up.me = Floor::Upstairs;
    start(up);
    seed_comfort();
    tap(462, 375);
    check(sheet() == ui::Sheet::None, "a short tap on INSIDE opens nothing upstairs");
    long_press(462, 375);
    check(sheet() == ui::Sheet::Chart, "a long press on INSIDE opens the chart upstairs");
    std::printf("comfort chart by touch: %d failed\n", g_fails);
  }

  // The heat and cooling arrows by touch. Downstairs: TOO WARM then SEND puts one arrow on the
  // UPSTAIRS tile; a tap on it takes it back. Upstairs: a tap clears them and the downstairs view
  // shows the message; a tap on the message removes it.
  {
    std::printf("temperature arrows by touch:\n");
    const auto shown = [] { return (int)g_h->panel.view().req.n; };
    start(p4);
    tap(462, 375);
    tap(131, 185);  // TOO WARM
    tap(400, 297);  // SEND
    pump(300);
    check(shown() == 1 && g_h->panel.view().req.ask[0] == Ask::MildCool, "TOO WARM then SEND puts one mild cooling arrow on the tile");
    capture("req_t1_sent");
    tap(374, 98);  // the arrow
    check(shown() == 0 && g_h->panel.requests().n == 0, "a tap on the arrows downstairs takes them back");
    start(p4);
    put_arrows({Ask::MildHeat});
    pump(300);
    check(shown() == 1, "an arrow is up downstairs");
    check(!g_h->panel.view().req.acted, "no message yet");
    Setup up = p4;
    up.me = Floor::Upstairs;
    start(up);
    put_arrows({Ask::MildHeat});
    pump(300);
    tap(374, 98);
    check(shown() == 0, "a tap on the arrows upstairs clears them");
    // The downstairs panel hears of it through the radio in the real units; here its own state.
    start(p4);
    put_arrows({}, true);
    pump(300);
    check(g_h->panel.view().req.acted, "the downstairs view shows the message");
    tap(100, 235);  // the since line
    check(!g_h->panel.view().req.acted, "a tap on the message removes it");
    std::printf("temperature arrows by touch: %d failed\n", g_fails);
  }

  // Tile messages (Mike, 2026-11-07): a tap on the own tile's line opens the keyboard; SEND shows the
  // message on that floor's tile on both panels; a tap on it takes it away. The other panel's view
  // is the other Setup, given the message as if heard (restore_notes).
  {
    std::printf("tile messages by touch:\n");
    const char *kText = "need to wash my clothes today before 3PM";
    const char *kOther = "dinner at 6";
    Setup upn = p4;
    upn.me = Floor::Upstairs;
    const auto sheet = [] { return ui::detail::g_sheet; };
    const auto fnote = [](Floor f) { return g_h->panel.view().floor[(int)f].note; };
    const auto fline = [](Floor f) { return std::string(g_h->panel.view().floor[(int)f].line); };
    const auto hear = [](Floor f, const char *text) {  // a message of the other floor, as if heard
      NoteState ns[2] = {};
      NoteState &n = ns[(int)f];
      std::snprintf(n.text, sizeof(n.text), "%s", text);
      n.set = g_h->host.w.utc;
      n.until = n.set + 4 * 3600;
      n.since = n.set;
      n.ver = 1;
      g_h->panel.restore_notes(ns);
      pump(300);
    };
    // Upstairs panel: the own tile is the top one, its line at (100, 235).
    start(upn);
    const std::string line_before = fline(Floor::Upstairs);
    // The status chevron: 14 px after the line, 40 px wide, centred at tile y 166 (tile at 12, 74).
    tap(12 + 24 + ui::detail::text_width(line_before.c_str(), ui::detail::B20) + 14 + 20, 74 + 166);
    check(sheet() == ui::Sheet::Status, "a tap on the chevron opens the status sheet, not the editor");
    ui::open_sheet(ui::Sheet::None);
    pump(300);
    tap(100, 235);
    check(sheet() == ui::Sheet::Note, "a tap on the own line opens the message editor");
    pump(400);
    capture("65_note_editor");
    type_note(kText);
    pump(200);
    capture("66_note_editor_typed");
    check(tap_label("SEND"), "the editor has a SEND button");
    pump(300);
    check(sheet() != ui::Sheet::Note, "SEND closes the editor");
    check(fnote(Floor::Upstairs), "SEND shows the message on the own tile");
    capture("68_note_upstairs_own");
    const NoteState sent = g_h->panel.note(Floor::Upstairs);
    check(std::strstr(sent.text, "wash my clothes") != nullptr, "the message text is kept");
    tap(100, 150);  // elsewhere in the status zone: the word
    check(sheet() == ui::Sheet::Status, "a tap elsewhere in the own status zone still opens the status sheet");
    ui::open_sheet(ui::Sheet::None);
    pump(300);
    tap(100, 235);
    check(!fnote(Floor::Upstairs), "a tap on the own message takes it away");
    check(fline(Floor::Upstairs) == line_before, "the line comes back");
    check(sheet() == ui::Sheet::None, "the tap did not open the editor");

    // The downstairs panel's view of the UPSTAIRS tile, two lines.
    start(p4);
    hear(Floor::Upstairs, kText);
    check(fnote(Floor::Upstairs), "the downstairs panel shows the upstairs message");
    capture("67_note_on_downstairs_panel");
    tap(100, 235);
    check(sheet() == ui::Sheet::None && fnote(Floor::Upstairs), "the other floor's message line doesn't respond");
    // A message on each tile.
    check(g_h->panel.set_note(kOther, 3600), "downstairs writes its own message");
    pump(300);
    check(fnote(Floor::Downstairs) && fnote(Floor::Upstairs), "a message on each tile");
    capture("69_note_both_floors");
    tap(100, 444);
    check(!fnote(Floor::Downstairs) && fnote(Floor::Upstairs), "a tap on the downstairs own line takes only its message away");

    // Upstairs clearing an arrow takes the upstairs message away.
    start(upn);
    put_arrows({Ask::MildHeat});
    check(g_h->panel.set_note(kText, 3600), "upstairs writes a message");
    pump(300);
    check(fnote(Floor::Upstairs), "the upstairs message shows");
    tap(374, 98);  // the arrow
    check(g_h->panel.view().req.n == 0, "the arrows are cleared");
    check(!fnote(Floor::Upstairs), "clearing the arrows upstairs takes the upstairs message away");
    std::printf("tile messages by touch: %d failed\n", g_fails);
  }

  // The outside history chart by touch (Mike, 2026-11-07): a long press on the Outside tile opens it on
  // either panel and a short tap does nothing; the left arrow steps to the day before, the right one
  // comes back, the X closes. The day is checked by the sheet's labels.
  {
    std::printf("outside chart by touch:\n");
    const auto sheet = [] { return ui::detail::g_sheet; };
    const int kOutX = 662, kOutY = 168;
    // The chart's arrows sit after the title (ui_outside.cpp: card at 8, 8; left edge 28 + title + 22, 48 x 34,
    // the right one 264 further on) and the X is at (756, 37).
    const int ax = 8 + 28 + ui::detail::text_width("OUTSIDE", ui::detail::J23) + 22;
    const int kPrevX = ax + 24, kPrevY = 45, kNextX = ax + 264 + 24, kNextY = 45, kCloseX = 756, kCloseY = 37;
    // The day's name is drawn into the card, not a label: a sum of the pixels between the arrows tells days apart.
    const auto title_sum = [&] {
      lv_refr_now(nullptr);
      uint32_t sum = 0;
      for (int y = 30; y < 62; y++)
        for (int x = kPrevX + 30; x < kNextX - 30; x++) sum = sum * 31 + g_fb[y * 800 + x].full;
      return sum;
    };
    Setup up = p4;
    up.me = Floor::Upstairs;
    for (int pass = 0; pass < 2; pass++) {
      const bool down = pass == 0;
      start(down ? p4 : up);
      seed_outside(g_h->host.w.utc, g_h->host.offset);
      tap(kOutX, kOutY);
      check(sheet() == ui::Sheet::None, down ? "a short tap on the Outside tile opens nothing downstairs" : "a short tap on the Outside tile opens nothing upstairs");
      long_press(kOutX, kOutY);
      check(sheet() == ui::Sheet::Outside, down ? "a long press opens the outside chart downstairs" : "a long press opens the outside chart upstairs");
      pump(400);
      if (down) capture("70_outside_today");
      const uint32_t today = title_sum();
      tap(kPrevX, kPrevY);
      pump(300);
      check(title_sum() != today, "the left arrow changes the day");
      if (down) capture("71_outside_earlier_day");
      tap(kNextX, kNextY);
      pump(300);
      check(title_sum() == today, "the right arrow comes back to today");
      tap(kCloseX, kCloseY);
      pump(300);
      check(sheet() == ui::Sheet::None, "the X closes the chart");
    }
    // At night: the hours after sunset show the moon versions of the icons (shot 72).
    start(p1);
    seed_outside(g_h->host.w.utc, g_h->host.offset);
    long_press(kOutX, kOutY);
    check(sheet() == ui::Sheet::Outside, "a long press opens the outside chart at night");
    pump(400);
    capture("72_outside_night");
    ui::open_sheet(ui::Sheet::None);
    pump(200);
    std::printf("outside chart by touch: %d failed\n", g_fails);
  }

  // Repeating events, birthdays and holidays in the views; today is Sam's birthday.
  {
    Setup s = p5;
    s.now = at(2026, 11, 3, 18, 10, EDT);
    start(s);
    add_event("Piano", 2026, 10, 1, 16 * 60, 45, Repeat::Weekly);
    add_event("Sam", 1988, 11, 3, -1, 1, Repeat::Yearly, EventKind::Birthday);
    add_event("Mike & Jo", 2001, 11, 14, -1, 1, Repeat::Yearly, EventKind::Anniversary);
    add_event("Book club", 2026, 9, 17, 19 * 60, 90, Repeat::Monthly);
    add_event("Turkey dinner", 2026, 11, 26, 15 * 60, 180);
    add_event("Cabin", 2026, 11, 27, -1, 3);
    pump(400);
    const int32_t nov3 = (int32_t)days_from_civil(2026, 11, 3), nov26 = (int32_t)days_from_civil(2026, 11, 26);
    ui::show_calendar(ui::CalView::Month, nov3); pump(300); capture("cal_r1_month_repeats");
    ui::show_calendar(ui::CalView::Week, nov26); pump(300); capture("cal_r2_week_thanksgiving");
    ui::show_calendar(ui::CalView::Day, nov26); pump(300); capture("cal_r3_day_thanksgiving");
    ui::show_calendar(ui::CalView::Day, nov3); pump(300); capture("cal_r4_day_birthday");
    ui::show_calendar(ui::CalView::Edit, nov3, event_named("Sam", true)); pump(300); capture("cal_r5_edit_birthday");
    ui::show_calendar(ui::CalView::PickDate, nov3, event_named("Sam", true)); pump(300); capture("cal_r6_date_picker");
    ui::show_calendar(ui::CalView::PickLength, nov26, event_named("Turkey dinner")); pump(300); capture("cal_r7_length_picker");
    ui::show_calendar(ui::CalView::PickRepeat, nov3, event_named("Sam", true)); pump(300); capture("cal_r8_repeat_birthday");
    ui::show_calendar(ui::CalView::AskSeries, nov26, event_named("Piano", true)); pump(300); capture("cal_r9_ask_series");
    ui::show_calendar(ui::CalView::Closed, 0);
    pump(300);
    capture("cal_r10_strip_birthday");
  }

  // The date strip on each federal holiday and on a birthday and an anniversary (sheets/strips):
  // the dog in, then out (a narrower strip: the longer words step down or shorten).
  {
    struct D {
      int y, m, d;
      bool dog;
    } days[] = {{2027, 1, 1, false},  {2027, 1, 18, false}, {2027, 2, 15, false}, {2027, 5, 31, false},
                {2027, 6, 19, false}, {2027, 7, 4, false},  {2027, 9, 6, false},  {2027, 10, 11, false},
                {2027, 11, 11, false}, {2027, 11, 25, false}, {2026, 12, 25, false}, {2027, 11, 25, true},
                {2027, 4, 2, false},  {2027, 3, 9, false},  {2027, 4, 2, true},   {2026, 12, 25, true}};
    for (const D &d : days) {
      Setup s = p5;
      s.now = at(d.y, d.m, d.d, 18, 10, EDT);
      s.dog = d.dog ? Dog::Copper : Dog::None;
      start(s);
      if (d.m == 3) add_event("Sam", 1988, 3, 9, -1, 1, Repeat::Yearly, EventKind::Birthday);
      if (d.m == 4) add_event("Mike & Jo", 2001, 4, 2, -1, 1, Repeat::Yearly, EventKind::Anniversary);
      if (d.m == 12 && d.dog) add_event("Sam", 1988, 12, 25, -1, 1, Repeat::Yearly, EventKind::Birthday);
      pump(300);
      strip_row();
      if (d.m == 12 && d.dog) {  // two messages: they take turns every 8 s
        pump(8000);
        strip_row();
      }
    }
    std::string path = g_out + "/sheets/strips.rgb";
    FILE *f = std::fopen(path.c_str(), "wb");
    if (f) {
      std::fwrite(g_strips.data(), 1, g_strips.size(), f);
      std::fclose(f);
      std::printf("strips %d\n", (int)(g_strips.size() / (800 * 3)));
    }
  }

  // The Zambretti demo (Settings): the list, and the outside tile showing the one chosen.
  {
    start(p4);
    const int picks[6] = {0, 7, 18, 21, 27, 28};
    const char *names[6] = {"zdemo_a_day", "zdemo_h_day", "zdemo_s_night", "zdemo_v_night", "zdemo_heat", "zdemo_cold"};
    for (int i = 0; i < 6; i++) {
      ui::zambretti_pick(picks[i], i == 2 || i == 3);
      pump(400);
      capture(names[i]);
    }
    ui::open_sheet(ui::Sheet::None);
    pump(200);
  }

  // Today's next calendar item on each floor's tile (Mike, 2026-11-11), and a dog out too long.
  // 12:30 PM on Monday 12 Oct: upstairs has the dentist at 2:30, downstairs a parcel at 3:30.
  {
    std::printf("tile calendar line and dog nudge:\n");
    const auto fview = [](Floor f) -> const FloorView & { return g_h->panel.view().floor[(int)f]; };
    const auto put = [](Controller &c, const char *title, int start, int len) {
      Event e;
      e.day = (int32_t)days_from_civil(2026, 10, 12);
      e.all_day = start < 0;
      e.start_min = (int16_t)(start < 0 ? 0 : start);
      e.length = (uint16_t)len;
      std::snprintf(e.title, sizeof(e.title), "%s", title);
      return c.save_event(e) != 0;
    };
    start(p4);
    const std::string since_dn = fview(Floor::Downstairs).line;
    check(put(g_h->demo.peer(), "Dentist", 14 * 60 + 30, 45), "the upstairs panel saves an event");
    check(put(g_h->panel, "Parcel pickup", 15 * 60 + 30, 60), "the downstairs panel saves an event");
    pump(600);
    check(fview(Floor::Upstairs).agenda && std::string(fview(Floor::Upstairs).agenda_title) == "Dentist", "the UPSTAIRS tile shows its next item");
    check(fview(Floor::Downstairs).agenda && std::string(fview(Floor::Downstairs).agenda_when) == "3:30 PM", "the DOWNSTAIRS tile shows its own");
    check(since_dn == fview(Floor::Downstairs).line, "the since line is still built underneath");
    capture("73_tile_calendar_line");
    // A long title is cut with dots to fit, on the own tile leaving room for the chevron.
    put(g_h->panel, "Call with the contractor about the deck", 13 * 60, 30);
    pump(300);
    capture("74_tile_calendar_long_title");
    // A tap on the calendar line is a tap on the line: the message editor, as before.
    tap(100, 444);
    check(ui::detail::g_sheet == ui::Sheet::Note, "a tap on the own calendar line opens the message editor");
    ui::open_sheet(ui::Sheet::None);
    pump(300);
    // A dog out 35 minutes with 31 F outside (dog_limit_min: 30 from 25 to 34 F since 2026-11-22): the pill reads
    // minutes and temperature and pulses.
    Setup cold = p3;
    cold.dog = Dog::Copper;
    cold.dog_min = 35;
    start(cold);
    check(g_h->panel.view().dog.alert && std::string(g_h->panel.view().dog.pill).find("COPPER OUT 35 min, ") == 0, "the pill shows the minutes and the temperature");
    capture("75_dog_out_too_long");
    cold.dog = Dog::Both;
    start(cold);
    check(std::string(g_h->panel.view().dog.pill).find("BOTH OUT 35 min") == 0, "both dogs out too long");
    capture("76_both_dogs_out_too_long");
    std::printf("tile calendar line and dog nudge: %d failed\n", g_fails);
  }

  // The presence sensor (Mike, 2026-11-11): "Away from desk" on the UPSTAIRS tile, as upstairs shows it
  // and as the downstairs panel hears it in STATE; the tenant's ring while nobody is near the upstairs
  // panel; and Settings > PRESENCE SENSOR. 12:30 PM on Monday 12 Oct.
  {
    std::printf("presence sensor:\n");
    // What the other panel's STATE says, delivered as if by radio (the demo's own copy keeps its status).
    const auto inject_state = [](uint8_t flags) {
      const OwnState &o = g_h->demo.peer().own();
      Msg m;
      m.type = MsgType::State;
      m.sender = kSenderUpstairs;
      m.seq = (uint16_t)(g_h->host.random32() | 1);
      m.u.state.status = (uint8_t)o.status;
      m.u.state.flags = (uint8_t)(kStateClockValid | flags);
      m.u.state.since = o.since;
      m.u.state.until = o.until;
      m.u.state.fallback = (uint8_t)o.fallback;
      m.u.state.clock = g_h->host.w.utc;
      m.u.state.clock_quality = kClockManual;
      uint8_t buf[kMaxMsg];
      size_t n = encode(m, buf, sizeof(buf));
      if (n) g_h->panel.on_radio(buf, n);
    };
    // The upstairs panel itself, Busy, with the sensor on and someone walking about.
    Setup up = p4;
    up.me = Floor::Upstairs;
    up.mine = Status::Busy;
    up.peer = Status::Open;
    g_sim_presence_fitted = true;
    start(up);
    g_h->host.pres = true;
    pump(500);
    check(g_h->panel.view().floor[(int)Floor::Upstairs].away_desk &&
              std::string(g_h->panel.view().floor[(int)Floor::Upstairs].line) == "Away from desk",
          "the UPSTAIRS tile says Away from desk on the upstairs panel");
    capture("77_tile_away_from_desk_upstairs");
    // Settings > PRESENCE SENSOR, with the sensor seeing someone; and the tile in the list.
    ui::open_sheet(ui::Sheet::Presence);
    pump(300);
    check(g_h->panel.view().presence.seen_now, "the settings page's live line has the sensor");
    capture("80_settings_presence_page");
    ui::open_sheet(ui::Sheet::Settings);
    ui::scroll_sheet(400);
    pump(300);
    capture("81_settings_presence_tile");
    g_h->host.pres = false;
    g_sim_presence_fitted = false;
    ui::open_sheet(ui::Sheet::None);
    // The downstairs panel: the same tile, from the flag in STATE.
    Setup dn = p4;
    dn.peer = Status::Busy;
    start(dn);
    inject_state(kStateAwayDesk);
    pump(300);
    check(g_h->panel.view().floor[(int)Floor::Upstairs].away_desk &&
              std::string(g_h->panel.view().floor[(int)Floor::Upstairs].line) == "Away from desk",
          "the UPSTAIRS tile says Away from desk on the downstairs panel");
    capture("78_tile_away_from_desk_downstairs");
    // The tenant rings while nobody has been near the upstairs panel for 15 minutes.
    start(dn);
    g_h->demo.next_auto_answer();  // Come on, Not now, Off: nobody answers, so the ring keeps waiting
    g_h->demo.next_auto_answer();
    inject_state(kStateNobodyNear);
    pump(300);
    g_h->panel.tap_bell();
    pump(600);
    check(std::string(g_h->panel.view().toast) == "No one is near the panel", "the ring says no one is near the panel");
    capture("79_ring_no_one_near_the_panel");
    std::printf("presence sensor: %d failed\n", g_fails);
  }

  // The longest titles (a long day name, a week across the new year) and a six-week month, whose
  // days keep one lane: three events on one day show one and "+2".
  {
    start(p5);
    const int32_t jan15 = (int32_t)days_from_civil(2027, 1, 15);
    const char *names[3] = {"Dentist", "Book club", "Pick up Al"};
    for (int i = 0; i < 3; i++) {
      Event e;
      e.day = jan15;
      e.start_min = (int16_t)(9 * 60 + i * 120);
      std::snprintf(e.title, sizeof(e.title), "%s", names[i]);
      g_h->panel.save_event(e);
    }
    pump(300);
    ui::show_calendar(ui::CalView::Day, (int32_t)days_from_civil(2026, 9, 30)); pump(300); capture("cal_x_day_long_title");
    ui::show_calendar(ui::CalView::Week, (int32_t)days_from_civil(2026, 12, 31)); pump(300); capture("cal_x_week_new_year");
    ui::show_calendar(ui::CalView::Month, jan15); pump(300); capture("cal_x_month_six_weeks");
  }

  // Substatuses (Mike, 2026-11-26): a long press on the own status opens the menu for the status now,
  // over the right side; an option applies at once (the own tile's badge and line change under it);
  // the other panel's DOORBELL shows the rung floor's words. The Away names are the fallbacks here.
  {
    std::printf("substatus:\n");
    namespace D = ui::detail;
    const auto own_line = [](Floor f) { return std::string(g_h->panel.view().floor[(int)f].line); };
    // (a) Open, by day: the long press, Courtesy ring outlined.
    Setup s = p4;
    s.mine = Status::Open;
    s.peer = Status::Busy;
    start(s);
    tap(120, 330);  // a short tap on the own status: still the status sheet
    check(D::g_sheet == ui::Sheet::Status, "a tap on the own status opens the status sheet");
    ui::open_sheet(ui::Sheet::None);
    pump(200);
    long_press(120, 330, 900, 400);
    check(D::g_sheet == ui::Sheet::Sub, "a long press opens the substatus menu, not the status sheet");
    capture("sub_a_open_options_day");
    // (b) Free passage, tapped in the menu: the tile's ring badge and line show at once, under it.
    tap(600, 74 + 56 + 37);  // the first option
    pump(300);
    check(g_h->panel.own().sub == Sub::Free && D::g_sheet == ui::Sheet::Sub, "Free passage applied, the menu stays");
    check(own_line(Floor::Downstairs).find("Free passage since ") == 0, "the line reads Free passage since");
    capture("sub_b_open_free_menu_open");
    tap(600, 74 + 328 + 32);  // Done
    pump(300);
    check(D::g_sheet == ui::Sheet::None, "Done closes the menu");
    capture("sub_b_open_free_passage");
    // The upstairs panel's view of it: COME ON IN on its doorbell (the demo's peer is this panel's other floor).
    check(std::string(g_h->demo.peer().view().bell.words) == "COME ON IN", "the other panel's DOORBELL reads COME ON IN");
    // A tap outside closes it too.
    long_press(120, 330, 900, 400);
    tap(200, 150);
    check(D::g_sheet == ui::Sheet::None, "a tap outside the menu closes it");
    // Private: a long press does nothing.
    g_h->panel.choose_status(Status::Private);
    pump(800);
    long_press(120, 330, 900, 400);
    check(D::g_sheet == ui::Sheet::None, "no menu for Private");
    // (c) Busy, Prefer no passage: the red doorbell, by day; the long line wraps under the option.
    s = p4;  // mine Busy
    start(s);
    g_h->panel.choose_sub(Sub::PreferNo);
    pump(600);
    capture("sub_c_busy_prefer_no_tile_day");
    ui::open_sheet(ui::Sheet::Sub);
    pump(400);
    capture("sub_c_busy_prefer_no_day");
    // (d) Sleeping: Quiet passage (its default, the bell with a slash) outlined.
    s = p4;
    s.mine = Status::Sleeping;
    start(s);
    ui::open_sheet(ui::Sheet::Sub);
    pump(400);
    capture("sub_d_sleeping_options_day");
    // (e) Away, the upstairs panel: All out and the two fallback names.
    s = p4;
    s.me = Floor::Upstairs;
    s.mine = Status::Away;
    s.peer = Status::Open;
    start(s);
    ui::open_sheet(ui::Sheet::Sub);
    pump(400);
    capture("sub_e_away_upstairs_options");
    g_h->panel.choose_sub(Sub::OneOut1);
    pump(400);
    check(own_line(Floor::Upstairs).find("Person 1 out since ") == 0, "the line reads Person 1 out since");
    capture("sub_e_away_person_out");
    // (f) The downstairs panel's DOORBELL for the upstairs floor's states.
    struct Bw { Status st; Sub sub; const char *name, *words; };
    const Bw bws[] = {{Status::Open, Sub::Quiet, "sub_f_doorbell_come_in_quietly", "COME IN QUIETLY"},
                      {Status::Private, Sub::None, "sub_f_doorbell_do_not_disturb", "DO NOT DISTURB"},
                      {Status::Busy, Sub::PreferNo, "sub_f_doorbell_only_if_needed", "ONLY IF NEEDED"},
                      {Status::Open, Sub::Free, "sub_f_doorbell_come_on_in", "COME ON IN"}};
    for (const Bw &b : bws) {
      s = p4;
      s.peer = b.st;
      start(s);
      if (b.sub != default_sub(b.st)) g_h->demo.peer().choose_sub(b.sub);
      pump(600);
      check(std::string(g_h->panel.view().bell.words) == b.words, b.words);
      capture(b.name);
    }
    // A press on COME IN QUIETLY sends nothing.
    s = p4;
    s.peer = Status::Open;
    start(s);
    g_h->demo.peer().choose_sub(Sub::Quiet);
    pump(600);
    tap(663, 375);
    pump(300);
    check(g_h->panel.view().bell.out == BellOut::Idle, "a press with the other floor's bell off sends nothing");
    // (g) By night: the menus and the doorbell words.
    s = p1;  // night, mine Private
    s.mine = Status::Busy;
    start(s);
    g_h->panel.choose_sub(Sub::PreferNo);
    pump(600);
    ui::open_sheet(ui::Sheet::Sub);
    pump(400);
    capture("sub_g_busy_prefer_no_night");
    s = p1;
    s.mine = Status::Open;
    start(s);
    g_h->panel.choose_sub(Sub::Free);
    pump(600);
    ui::open_sheet(ui::Sheet::Sub);
    pump(400);
    capture("sub_g_open_free_night");
    s = p1;
    s.mine = Status::Sleeping;
    start(s);
    ui::open_sheet(ui::Sheet::Sub);
    pump(400);
    capture("sub_g_sleeping_options_night");
    s = p1;
    s.peer = Status::Sleeping;  // the upstairs floor asleep, Prefer no passage
    start(s);
    g_h->demo.peer().choose_sub(Sub::PreferNo);
    pump(600);
    capture("sub_g_doorbell_only_if_needed_night");
    s = p1;
    s.peer = Status::Private;
    start(s);
    pump(300);
    capture("sub_g_doorbell_do_not_disturb_night");
    std::printf("substatus: %d failed\n", g_fails);
  }
  light_scenarios();
  shot_scenarios(p4);
  return 0;
}
