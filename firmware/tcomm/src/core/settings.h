// Everything Mike can change in Settings, with starting values. Values Mike chose are marked MIKE;
// values from the handoff are HANDOFF; values I picked to fill a gap are PROPOSED.
#pragma once
#include "types.h"

namespace tc {

// What a doorbell does on the receiving panel, by that panel's own status.
enum class Chime : uint8_t { None = 0, Normal = 1, Soft = 2 };
struct KnockRule {
  Chime chime;
  bool banner;  // show "Doorbell from upstairs" with Come on / Not now
  bool save;    // Away: keep it and show it when the person is back
};

enum class NightLevel : uint8_t { Dim = 0, Dimmer = 1, Dimmest = 2 };

struct Settings {
  Floor floor = Floor::Downstairs;  // "THIS UNIT IS"; the boards show the downstairs unit

  // Sound. MIKE (2026-10-21): the chime at 90 by day; 80 is right at night.
  uint8_t volume = 90;
  uint8_t quiet_volume_cap = 80;
  uint16_t quiet_start_min = 22 * 60;  // PROPOSED quiet hours 10 PM to 7 AM
  uint16_t quiet_end_min = 7 * 60;
  uint8_t soft_chime_drop = 15;        // PROPOSED: Busy's soft chime plays this much below the volume
  uint8_t ringtone = 0;                // an id from synth.h; 0 = none chosen yet (the soft chime plays)

  // HANDOFF behavior table, changeable in Settings later.
  KnockRule knock[kStatusCount] = {
      {Chime::Normal, true, false},  // Open: chime at the set volume, banner
      {Chime::Soft, true, false},    // Busy: soft chime, banner
      {Chime::None, true, false},    // Private: banner only, screen wakes
      {Chime::None, true, false},    // Sleeping: banner only, screen wakes at night level
      {Chime::None, false, true},    // Away: saved, shown on return
  };

  // Backlight register values (lower is brighter; 255 is black). MIKE: 224 is right for midnight.
  uint8_t backlight_day = 0;      // PROPOSED full brightness
  uint8_t backlight_evening = 128;  // PROPOSED, tune on the panel
  NightLevel night_level = NightLevel::Dimmest;
  bool screen_off_overnight = false;  // HANDOFF: option exists, off by default; the hours: screen_off_start_min
  uint32_t touch_wake_ms = 30000;     // HANDOFF: back to dim 30 s after the last touch

  int16_t temp_offset_tenths_f = 0;  // local sensor correction, 1 F steps in the UI

  // Status rules
  // No longer read: the timer sheet always starts on Open (Mike, 2026-11-23). Saved panels hold Busy
  // here and nothing in Settings changes it, so the sheet doesn't use it. Kept for the saved layout.
  Status timer_fallback_default = Status::Open;
  // No longer used: both dogs can be out (Mike, 2026-10-25), so each button always works. Kept so
  // saved settings keep their layout.
  bool dog_tap_blocked_when_other_out = true;

  // Sky. A placeholder in the Eastern time zone (Washington, DC). The panels' own location goes in
  // the untracked secrets.h as TCOMM_LATITUDE and TCOMM_LONGITUDE, and tcomm.ino puts it here.
  float latitude = 38.9f;
  float longitude = -77.0f;
  char tz[48] = "EST5EDT,M3.2.0,M11.1.0";

  uint16_t outside_stale_min = 15;  // HANDOFF: dashes after 15 minutes without an OUTSIDE reading

  // MIKE (2026-11-05): the campsite screensaver starts after this many minutes without a touch,
  // 10 to begin with, changed in Settings a minute, 5 minutes or an hour at a time. The settings
  // saved by versions 1 to 3 (board_storage.cpp) are the bytes up to here.
  uint16_t screensaver_min = 10;

  // MIKE (2026-11-05): with the screen off overnight, it's dark from 10 PM to 6 AM by the clock and
  // dim at night outside those hours (brightness.h). Local minutes of the day; start after end wraps
  // midnight. Version 4 ended at screensaver_min: keep new fields after these.
  uint16_t screen_off_start_min = 22 * 60;
  uint16_t screen_off_end_min = 6 * 60;

  // Version 6 of the saved settings (board_storage.cpp, settings_migrate.h) ends here: new fields
  // go after these, and a saved older layout gets these at their values below.
  // The presence sensor (Mike, 2026-11-11; docs/presence-sensor.md): one plain on/off sensor on the
  // UPSTAIRS panel's isolated input DI0. Nothing it does happens until it is switched on here.
  bool presence_fitted = false;     // a sensor is wired up
  bool presence_active_high = true; // the level read from the input that means "someone is there"
  uint16_t presence_hold_s = 60;    // how long after the last activity the place counts as occupied
  // Which house events the upstairs panel reports to the Pi (NoticeKind bits, protocol.h); it was
  // kept in the controller and reset at every start. 0xDF = kNoticeDefaultMask (checked in controller.cpp):
  // knock, urgent and mild arrow, mail, dog out, note and ring (Mike, 2026-11-15: mail and ring push
  // the phones; Mike, 2026-11-18: mild arrows and notes push his phone too).
  uint8_t notice_mask = 0xDF;
};

constexpr uint16_t kPresenceHoldLeast = 10;   // seconds
constexpr uint16_t kPresenceHoldMost = 600;
constexpr uint16_t kPresenceHoldStep = 10;

constexpr uint16_t kScreensaverMinLeast = 1;      // PROPOSED: a minute
constexpr uint16_t kScreensaverMinMost = 24 * 60;  // PROPOSED: a day

inline uint8_t night_backlight(NightLevel n) {
  // PROPOSED steps toward Mike's 224. Names and steps are still open.
  switch (n) {
    case NightLevel::Dim: return 200;
    case NightLevel::Dimmer: return 212;
    default: return 224;
  }
}

inline const char *night_level_name(NightLevel n) {
  switch (n) {
    case NightLevel::Dim: return "Dim";
    case NightLevel::Dimmer: return "Dimmer";
    default: return "Dimmest";
  }
}

inline bool in_minute_window(int start, int end, int minute_of_day) {
  if (start == end) return false;
  if (start < end) return minute_of_day >= start && minute_of_day < end;
  return minute_of_day >= start || minute_of_day < end;  // wraps midnight
}

inline bool in_quiet_hours(const Settings &s, int minute_of_day) {
  return in_minute_window(s.quiet_start_min, s.quiet_end_min, minute_of_day);
}

// The hours the screen is dark when screen_off_overnight is on (10 PM to 6 AM to begin with).
inline bool in_screen_off_hours(const Settings &s, int minute_of_day) {
  return in_minute_window(s.screen_off_start_min, s.screen_off_end_min, minute_of_day);
}

}  // namespace tc
