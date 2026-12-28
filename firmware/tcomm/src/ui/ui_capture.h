// The upstairs main screen as a picture for Mike's phone (Mike, 2026-12-15): LVGL draws the main screen,
// band by band, into a buffer the controller owns, never onto the panel. Same code whatever the panel is
// doing (screensaver running or not, with or without its copy of the main screen, backlight dark), and
// it never wakes or lights the panel: no touch, no activity, no backlight, no screensaver stop.
//
// The panel's frame buffer, the screensaver's copy of the main screen and LVGL's own draw buffer (lent to
// the scene while the screensaver runs) are never read or written: LVGL is pointed at the band for the
// one redraw and then put back exactly as it was. An open sheet (Settings, the calendar, the chart...) is
// left out of the picture, the bare main screen (Mike, 2026-12-15); banners and toasts stay in it.
#pragma once
#include <stdint.h>

namespace ui {

// Called for each row drawn, in order: y, then 800 RGB565 pixels (little-endian, as LVGL draws them).
// false: take no more rows (this one wasn't taken either).
typedef bool (*CaptureRowFn)(void *ctx, int y, const uint16_t *px);

// Draws rows y0 .. y0+n-1 of the main screen into band (800 x band_rows pixels; n is cut to band_rows and
// to the screen's bottom) and hands them to row one by one. With the LVGL lock held (the controller's
// tick runs inside the LVGL task). ORs into *flags (tc::ShotFlag, core/screen_shot.h): kShotSheet when a
// sheet was open and left out, kShotSaver when the screensaver is running.
// Returns the rows `row` took (it stops at the first false; the rest of the band is drawn and dropped),
// 0 = not now (a screensaver reveal is running, or LVGL is mid-redraw: try again a tick later), -1 = can't
// (no display, bad arguments, or LVGL drew something other than whole rows in order).
// Costs about 1/30 of a full redraw for a 16-row band (a full redraw is 244-262 ms on the panel).
int main_screen_rows(int y0, int n, uint16_t *band, int band_rows, CaptureRowFn row, void *ctx, uint8_t *flags);

}  // namespace ui
