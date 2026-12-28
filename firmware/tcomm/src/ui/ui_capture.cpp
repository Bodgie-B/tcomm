// The main screen drawn off-screen, band by band, for the picture on Mike's phone. See ui_capture.h.
// Built on the panel and in the PC simulator (tools/build_sim.sh compiles ui/*.cpp); the screensaver
// exists on the panel only (ss_host.cpp), so in the simulator it is never running.
#include "ui_capture.h"
#include "ui_internal.h"   // g_sheet_root: the open sheet, left out of the picture
#include "../core/screen_shot.h"   // kShotW, kShotH and the part flags
#if defined(ESP_PLATFORM)
#include "ss_host.h"
#endif

namespace ui {

namespace {

static_assert(sizeof(lv_color_t) == sizeof(uint16_t), "LVGL draws RGB565, as the picture is packed");

#if defined(ESP_PLATFORM)
bool saverRunning() { return screensaver_running(); }
bool saverRevealing() { return screensaver_revealing(); }
#else
bool saverRunning() { return false; }
bool saverRevealing() { return false; }
#endif

// The one capture under way: what the stream flush hands the rows to.
struct Capture {
  CaptureRowFn row;
  void *ctx;
  int y0, y1;     // the rows asked for
  int next;       // the row expected next
  int taken;      // rows `row` took
  bool stop;      // `row` said no: the rest are drawn and dropped
  bool bad;       // LVGL flushed something other than whole rows in order
};
Capture *g_cap = nullptr;

// LVGL's flush while it draws into the band: each row to the caller, in order. The band is the full
// width (the area asked for is), so a flush that isn't, or comes out of order, means something is wrong.
void streamFlush(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *px) {
  Capture *c = g_cap;
  if (c) {
    if (a->x1 != 0 || a->x2 != tc::kShotW - 1 || a->y1 != c->next || a->y2 < a->y1) {
      c->bad = true;
    } else {
      const int w = a->x2 - a->x1 + 1;
      const lv_color_t *src = px;
      for (int y = a->y1; y <= a->y2; ++y, src += w) {
        c->next = y + 1;
        if (c->stop || y < c->y0 || y > c->y1) continue;
        if (c->row(c->ctx, y, reinterpret_cast<const uint16_t *>(src))) c->taken++;
        else c->stop = true;
      }
    }
  }
  lv_disp_flush_ready(drv);
}

}  // namespace

int main_screen_rows(int y0, int n, uint16_t *band, int band_rows, CaptureRowFn row, void *ctx, uint8_t *flags) {
  lv_disp_t *d = lv_disp_get_default();
  if (!d || !d->driver || !d->refr_timer || !d->act_scr || !band || !row || band_rows < 1 || n < 1 || y0 < 0 ||
      y0 >= tc::kShotH)
    return -1;
  if (lv_disp_get_hor_res(d) != tc::kShotW || lv_disp_get_ver_res(d) != tc::kShotH) return -1;
  if (saverRevealing() || d->rendering_in_progress || g_cap) return 0;
  if (n > band_rows) n = band_rows;
  if (y0 + n > tc::kShotH) n = tc::kShotH - y0;

  // 1. Layout first, as LVGL's own redraw does: new objects get their places, and whatever that marks
  //    lands in LVGL's list now, so it is kept below and drawn on the panel in the usual way.
  lv_obj_update_layout(d->act_scr);
  if (d->prev_scr) lv_obj_update_layout(d->prev_scr);
  lv_obj_update_layout(d->top_layer);
  lv_obj_update_layout(d->sys_layer);

  // 2. Everything the redraw below changes, kept to put back exactly.
  lv_disp_drv_t *drv = d->driver;
  lv_disp_draw_buf_t *const db = drv->draw_buf;
  void (*const flush)(lv_disp_drv_t *, const lv_area_t *, lv_color_t *) = drv->flush_cb;
  void (*const monitor)(lv_disp_drv_t *, uint32_t, uint32_t) = drv->monitor_cb;
  const uint32_t direct = drv->direct_mode, full = drv->full_refresh;
  const uint16_t inv_p = d->inv_p;
  lv_area_t inv[LV_INV_BUF_SIZE];
  uint8_t joined[LV_INV_BUF_SIZE];
  memcpy(inv, d->inv_areas, sizeof inv);
  memcpy(joined, d->inv_area_joined, sizeof joined);
  const bool paused = d->refr_timer->paused;

  // 3. An open sheet is left out: the bare main screen (Mike, 2026-12-15). The flag is set directly, not
  //    through lv_obj_add_flag, which would mark the sheet's area and move a group's focus.
  lv_obj_t *const sheet = detail::g_sheet_root;
  const bool hide = sheet && !(sheet->flags & LV_OBJ_FLAG_HIDDEN);
  if (hide) {
    sheet->flags |= LV_OBJ_FLAG_HIDDEN;
    if (flags) *flags |= tc::kShotSheet;
  }

  // 4. LVGL draws into the band: partial mode, one buffer, rows handed on by streamFlush.
  lv_disp_draw_buf_t mine;
  lv_disp_draw_buf_init(&mine, band, nullptr, (uint32_t)tc::kShotW * (uint32_t)band_rows);
  Capture cap = {row, ctx, y0, y0 + n - 1, y0, 0, false, false};
  g_cap = &cap;
  drv->draw_buf = &mine;
  drv->direct_mode = 0;
  drv->full_refresh = 0;
  drv->flush_cb = streamFlush;
  drv->monitor_cb = nullptr;   // not a redraw of the panel: kept out of "info"'s redraw counts

  // 5. Just these rows, the whole width. LVGL's refresh itself, not lv_refr_now, which would also step
  //    every animation once in the middle of the screensaver's or the interface's own timing.
  d->inv_areas[0].x1 = 0;
  d->inv_areas[0].y1 = (lv_coord_t)y0;
  d->inv_areas[0].x2 = (lv_coord_t)(tc::kShotW - 1);
  d->inv_areas[0].y2 = (lv_coord_t)(y0 + n - 1);
  d->inv_area_joined[0] = 0;
  d->inv_p = 1;
  _lv_disp_refr_timer(d->refr_timer);

  // 6. All of it back as it was: LVGL's buffer, mode and flush, its list of what the panel still needs
  //    (the redraw above emptied it), its redraw timer (the redraw paused it), and the sheet.
  drv->draw_buf = db;
  drv->direct_mode = direct;
  drv->full_refresh = full;
  drv->flush_cb = flush;
  drv->monitor_cb = monitor;
  memcpy(d->inv_areas, inv, sizeof inv);
  memcpy(d->inv_area_joined, joined, sizeof joined);
  d->inv_p = inv_p;
  if (paused) lv_timer_pause(d->refr_timer);
  else lv_timer_resume(d->refr_timer);
  if (hide) sheet->flags &= ~(lv_obj_flag_t)LV_OBJ_FLAG_HIDDEN;
  g_cap = nullptr;

  // 7. The screensaver's state, for the Pi's message.
  if (flags && saverRunning()) *flags |= tc::kShotSaver;
  if (cap.bad) return -1;
  return cap.taken;
}

}  // namespace ui
