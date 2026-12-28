// The panel in a web page (Mike, 2026-12-01): the same controller, demo and interface code as the
// panel and the screenshot simulator, compiled to WebAssembly by tools/build_web.sh. The page drives
// it: real time in, touches in, the screen out as RGBA, and the synthesized sounds out as samples.
// The other floor is the demo's simulated panel, so a doorbell rung here is answered there.
#include <emscripten.h>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "app/controller.h"
#include "app/demo.h"
#include "app/mem_files.h"
#include "app/panel_app.h"
#include "core/civil.h"
#include "core/synth.h"
#include "lvgl.h"
#include "ui/ui.h"

using namespace tc;

static lv_color_t g_fb[800 * 480];
static lv_color_t g_draw[800 * 480];
static uint8_t g_rgba[800 * 480 * 4];
static bool g_dirty = true;

static void flush(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *px) {
  for (int y = a->y1; y <= a->y2; y++)
    for (int x = a->x1; x <= a->x2; x++) g_fb[y * 800 + x] = *px++;
  g_dirty = true;
  lv_disp_flush_ready(d);
}

static void play_sound(Sound s, uint8_t volume, uint8_t ringtone);

class WebPlatform : public Platform {
 public:
  uint32_t mono = 1000;
  WallTime w;
  int32_t offset = 0;
  Demo *demo = nullptr;
  uint32_t r = 7;
  uint8_t ringtone = 0;
  uint32_t mono_ms() override { return mono; }
  WallTime wall() override { return w; }
  // The page hands in the real time every step; a clock set by hand (Time and Date) is kept as a
  // difference from it, so the next step doesn't undo it.
  uint32_t real_utc = 0;
  int64_t skew = 0;
  void set_wall(uint32_t u, uint8_t q) override {
    skew = (int64_t)u - (int64_t)real_utc;
    w = WallTime{true, u, q};
  }
  int32_t utc_offset(uint32_t) override { return offset; }
  void radio_send(uint8_t to, const uint8_t *d, size_t n) override {
    // The page's gateway answers house notices as the real one does, so the kitchen light's button
    // isn't told it couldn't be reached. The answer goes in at the next step, not from inside a send.
    Msg m;
    if (to == kSenderGateway && decode(d, n, m) && m.type == MsgType::Notice) notice_seq = m.seq;
    if (demo) demo->from_panel(to, d, n);
  }
  uint16_t notice_seq = 0;  // waiting for its answer; 0 for none
  void play(Sound s, uint8_t v) override { play_sound(s, v, ringtone); }
  void set_backlight(uint8_t) override {}
  bool presence() override { return false; }
  uint32_t random32() override { return r = r * 1103515245u + 12345u; }
  uint8_t *read_file(const char *name, size_t &len) override { return files.read(*this, name, len); }
  void write_file(const char *name, uint8_t *buf, size_t len) override { files.write(*this, name, buf, len); }
  void append_line(const char *name, const char *header, const char *line) override {
    std::vector<uint8_t> &f = files.files[name];
    if (f.empty()) f.insert(f.end(), header, header + strlen(header));
    f.insert(f.end(), line, line + strlen(line));
  }
  // The comfort chart's REMOVE marks a line (as sim_main.cpp's SimPlatform does).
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
  WebPlatform host;
  Controller panel{host};
  Demo demo{host};
  PanelApp app{panel, host, &demo};
  Harness() { host.demo = &demo; }
};
static std::unique_ptr<Harness> g_h;

// The page plays the samples (Web Audio, 44.1 kHz mono); volume 0-100 as the panel's codec takes it.
static void play_sound(Sound s, uint8_t volume, uint8_t ringtone) {
  const size_t n = synth_frames(s, ringtone);
  if (n == 0) return;
  std::vector<int16_t> pcm(n);
  if (!synth(s, ringtone, pcm.data(), n)) return;
  EM_ASM({ if (Module.onSound) Module.onSound($0, $1, $2); }, pcm.data(), (int)n, (int)volume);
}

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
  bool updater_installed() override { return false; }   // no Wi-Fi update from a web page
  void start_updater() override {}
  void start_updater_both() override {}
  void dismiss_banner() override { g_h->app.dismiss_banner(); }
  void apply_settings(const Settings &s) override {
    g_h->app.apply_settings(s);
    g_h->host.ringtone = s.ringtone;
  }
  void set_clock_local(int64_t l) override { g_h->app.set_clock_local(l); }
  void clean_screen(bool on) override { g_h->app.clean_screen(on); }
  void preview(Sound s, uint8_t v) override {
    g_h->host.ringtone = g_h->panel.settings().ringtone;
    g_h->app.preview(s, v);
  }
  ui::DemoInfo demo_info() override { return g_h->app.demo_info(); }
  void demo(ui::DemoAction a) override { g_h->app.demo(a); }
  uint32_t save_event(const Event &e) override { return g_h->app.save_event(e); }
  bool delete_event(uint32_t id) override { return g_h->app.delete_event(id); }
  bool restore_event(uint32_t id) override { return g_h->app.restore_event(id); }
  uint32_t save_occurrence(uint32_t s, int32_t d, const Event &e) override { return g_h->app.save_occurrence(s, d, e); }
  bool delete_occurrence(uint32_t s, int32_t d) override { return g_h->app.delete_occurrence(s, d); }
  bool restore_occurrence(uint32_t s, int32_t d) override { return g_h->app.restore_occurrence(s, d); }
} g_proxy;

// A finger. A press always reaches LVGL for at least one read before its release, so a quick tap
// between two steps still counts.
static lv_point_t g_touch = {0, 0};
static bool g_pressed = false, g_seen = false, g_release = false;
static void touch_read(lv_indev_drv_t *, lv_indev_data_t *d) {
  d->point = g_touch;
  if (g_pressed && g_release && g_seen) { g_pressed = false; g_release = false; }
  d->state = g_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  if (g_pressed) g_seen = true;
}

static void step20() {
  Harness &h = *g_h;
  h.host.mono += 20;
  if (h.host.notice_seq) {
    Msg k;
    k.type = MsgType::Ack;
    k.sender = kSenderGateway;
    k.u.ack.seq = h.host.notice_seq;
    k.u.ack.type = (uint8_t)MsgType::Notice;
    h.host.notice_seq = 0;
    uint8_t b[16];
    h.panel.on_radio(b, encode(k, b, sizeof(b)));
  }
  h.panel.tick();
  h.demo.tick();
  ui::Frame f{&h.panel.view(), &h.panel.settings(), h.panel.own(), h.host.wall(), h.host.offset, h.host.mono, &h.panel};
  ui::render(f);
  while (ui::run_art_job()) {}
  lv_tick_inc(20);
  lv_timer_handler();
}

extern "C" {

// utc: seconds since 1970; offset: the viewer's local offset in seconds (east positive).
EMSCRIPTEN_KEEPALIVE void web_init(uint32_t utc, int32_t offset) {
  lv_init();
  static lv_disp_draw_buf_t buf;
  lv_disp_draw_buf_init(&buf, g_draw, nullptr, 800 * 480);
  static lv_disp_drv_t drv;
  lv_disp_drv_init(&drv);
  drv.hor_res = 800;
  drv.ver_res = 480;
  drv.flush_cb = flush;
  drv.draw_buf = &buf;
  lv_disp_drv_register(&drv);
  static lv_indev_drv_t idrv;
  lv_indev_drv_init(&idrv);
  idrv.type = LV_INDEV_TYPE_POINTER;
  idrv.read_cb = touch_read;
  lv_indev_drv_register(&idrv);
  g_h.reset(new Harness());
  static uint8_t scratch[32 * 1024];
  ui::set_art_scratch(scratch, sizeof(scratch));
  ui::init(g_proxy);

  Harness &h = *g_h;
  h.host.real_utc = utc;
  h.host.w = WallTime{true, utc, kClockNetwork};
  h.host.offset = offset;
  Settings st;
  st.floor = Floor::Upstairs;
  OwnState own;
  own.status = Status::Open;
  own.since = utc - 25 * 60;
  DogState dog;
  h.panel.begin(st, own, dog);
  h.panel.on_local_reading(true, 705, 450);
  h.demo.begin(h.panel);
  OwnState peer;
  peer.status = Status::Busy;
  peer.since = utc - 40 * 60;
  h.demo.set_peer(peer, true, 682, 480);
  for (int i = 0; i < 20; i++) step20();
  h.demo.gateway_outside(580, 62, Forecast::CloudSun, "Fair, mild");
  for (int i = 0; i < 35; i++) step20();
}

// Advances the panel by ms (real time since the last call) with the wall clock at utc.
EMSCRIPTEN_KEEPALIVE void web_step(int ms, uint32_t utc) {
  if (!g_h) return;
  g_h->host.real_utc = utc;
  g_h->host.w.utc = (uint32_t)((int64_t)utc + g_h->host.skew);
  if (ms > 200) ms = 200;   // a background tab: catch up a little, not all at once
  for (int t = 0; t < ms; t += 20) step20();
}

EMSCRIPTEN_KEEPALIVE void web_touch(int x, int y, int down) {
  g_touch = {(lv_coord_t)x, (lv_coord_t)y};
  if (down) { g_pressed = true; g_seen = false; g_release = false; }
  else if (g_pressed) g_release = true;
}

// The screen as RGBA when it changed since the last call, else null.
EMSCRIPTEN_KEEPALIVE uint8_t *web_frame() {
  if (!g_dirty) return nullptr;
  g_dirty = false;
  for (int i = 0; i < 800 * 480; i++) {
    uint16_t v = g_fb[i].full;
    uint8_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
    g_rgba[i * 4 + 0] = (uint8_t)(r << 3 | r >> 2);
    g_rgba[i * 4 + 1] = (uint8_t)(g << 2 | g >> 4);
    g_rgba[i * 4 + 2] = (uint8_t)(b << 3 | b >> 2);
    g_rgba[i * 4 + 3] = 255;
  }
  return g_rgba;
}

// The other floor and the gateway, for the page's demo buttons.
EMSCRIPTEN_KEEPALIVE void web_demo(int what) {
  if (!g_h) return;
  Demo &d = g_h->demo;
  switch (what) {
    case 0: d.peer_ring(); break;
    case 1: d.peer_next_status(); break;
    case 2: d.peer_toggle_dog(); break;
    case 3: d.peer_tap_mail(); break;
    case 4: d.gateway_next_outside(); break;
    case 5: d.gateway_toggle_lucy(); break;
    default: break;
  }
}

}  // extern "C"
