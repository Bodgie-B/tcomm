// The LVGL interface (LVGL 8.4). It draws a tc::View and turns touches into Actions; it holds no
// application state of its own beyond which sheet is open. Call everything with the LVGL lock held.
#pragma once
#include "../app/controller.h"

namespace ui {

struct DemoInfo {
  bool available = false;
  bool unplugged = false;
  int auto_answer = 0;  // 0 Come on, 1 Not now, 2 Off
  int phase = 6;        // 0-5 forced phase, 6 = clock
  char display[64] = "";  // the display test's current choice; empty where there is none
  bool strips = false;    // artwork drawn through internal RAM
};

enum DemoAction {
  kDemoPeerStatus,
  kDemoPeerPlug,
  kDemoPeerRing,
  kDemoPeerDog,
  kDemoLucy,
  kDemoOutside,
  kDemoAutoAnswer,
  kDemoPhase,
  kDemoDisplay,  // display tests: next clock and buffer choice
  kDemoStrips,   // display tests: strip drawing on or off
  kDemoPeerMail, // the other floor taps its mail badge
};

class Actions {
 public:
  virtual ~Actions() {}
  virtual void choose_status(tc::Status s) = 0;
  virtual void start_timer(tc::Status s, uint32_t seconds, tc::Status fallback) = 0;
  // A substatus of the current status (Mike, 2026-11-26), from the menu a long press on the own
  // status opens. A default body, so a build without it still links.
  virtual void choose_sub(tc::Sub s) { (void)s; }
  virtual void tap_bell() = 0;
  // The kitchen light's button, upstairs only (Mike, 2026-12-27), or a swatch of its menu: "Red 60".
  virtual void tap_light(const char *pick = nullptr, int lamp = 0) { (void)pick, (void)lamp; }  // lamp 1: the front patio, 2: the carport (2026-12-28)
  virtual void tap_dog() = 0;
  virtual void tap_mail() = 0;
  virtual void tap_nomail() = 0;  // the no-mail badge, left of the mail badge (Mike, 2026-11-18)
  // The comfort survey (downstairs): the answer, the arrow picked and whether it was sent.
  virtual void comfort_answer(tc::Feel f, tc::Ask ask, tc::AskSent sent) = 0;
  virtual void tap_requests() = 0;  // the heat and cooling arrows on the UPSTAIRS tile
  virtual void tap_acted() = 0;     // downstairs: "Action taken on temperature"
  // The comfort chart: the tenant removes answer n (downstairs); and comfort.csv read whole
  // (Platform::read_file; free it with free_file). Null when there's no file.
  virtual bool comfort_remove(uint32_t n) = 0;  // false: not taken (upstairs, or no such answer)
  virtual uint8_t *read_file(const char *name, size_t &len) {
    (void)name;
    len = 0;
    return nullptr;
  }
  virtual void free_file(uint8_t *p) { (void)p; }
  virtual void answer(bool come_on) = 0;
  virtual void dismiss_banner() = 0;
  virtual void apply_settings(const tc::Settings &s) = 0;
  virtual void set_clock_local(int64_t local_seconds) = 0;  // the platform applies the time-zone rules
  virtual void clean_screen(bool on) = 0;
  virtual void preview(tc::Sound s, uint8_t volume) = 0;
  virtual bool floor_locked() { return false; }  // Settings hides the floor swap when true
  virtual bool updater_installed() { return false; }  // Settings > Update over Wi-Fi
  virtual void start_updater() {}
  virtual void start_updater_both() {}  // Update over Wi-Fi > Both panels (Controller::update_both)
  // This panel's own tile message (note.h): the keyboard's SEND (text, how long), or a tap on it.
  virtual void set_note(const char *text, uint32_t duration_s) {
    (void)text;
    (void)duration_s;
  }
  virtual void clear_note() {}
  // Voice notes (docs/voice-notes/DESIGN.md; the Controller's voice_* do the work, View::voice shows
  // it). Default bodies, so a build or a test without voice still links.
  // PRESSED on the mic key (Dictation) or the own floor's badge (Message). False: not started.
  virtual bool voice_press(tc::VoicePurpose p) {
    (void)p;
    return false;
  }
  virtual void voice_stop() {}    // a hold released (the 0.6 s rule, check fix C2), STOP, the red mic key
  virtual void voice_cancel() {}  // CANCEL, PRESS_LOST before 0.6 s, the recorder or keyboard closed
  virtual void voice_done() {}    // the result was inserted, or the recorder closed after it
  virtual bool voice_send(const char *text) {  // SEND on the result screen (text possibly edited)
    (void)text;
    return false;
  }
  virtual bool voice_dismiss() { return false; }  // one tap on the arrival dialog, after its 700 ms guard
  // The badge row is open and ready (before START): called every render while it is, so View::voice.level
  // carries the live microphone meter. Stops by itself a second after the calls stop.
  virtual void voice_meter() {}
  virtual DemoInfo demo_info() = 0;
  virtual void demo(DemoAction a) = 0;
  // The calendar. save_event returns the event's id, or 0 if it couldn't be kept (the calendar is
  // full, or the event was deleted meanwhile).
  virtual uint32_t save_event(const tc::Event &e) = 0;
  virtual bool delete_event(uint32_t id) = 0;
  virtual bool restore_event(uint32_t id) = 0;
  // One occurrence of a series on its own ("just this one"): see tc::Controller.
  virtual uint32_t save_occurrence(uint32_t series, int32_t day, const tc::Event &e) = 0;
  virtual bool delete_occurrence(uint32_t series, int32_t day) = 0;
  virtual bool restore_occurrence(uint32_t series, int32_t day) = 0;
};

struct Frame {
  const tc::View *view;
  const tc::Settings *settings;
  tc::OwnState own;
  tc::WallTime wall;
  int32_t utc_offset;
  uint32_t mono_ms;
  tc::CalendarSource *events;  // the calendar
};

void init(Actions &actions);
void render(const Frame &f);

// The large artwork (sky, floor tiles, outside, doorbell) is drawn off the interface task, so a
// redraw never freezes touch. The panel calls this from its own drawing task; the simulator calls
// it after each step. Draws one waiting piece and returns true, or returns false if none waits.
// It touches no LVGL objects, so it doesn't need the LVGL lock.
bool run_art_job();
// Memory the jobs draw in, a strip of rows at a time (the panel gives it fast internal RAM).
// Without it they draw straight into their PSRAM canvases. A job reads it once as it starts; after
// set_art_scratch(nullptr, 0) the old memory may be freed once art_scratch_busy() is false (a
// job that began before may still be drawing in it until then).
void set_art_scratch(uint8_t *buf, size_t bytes);
bool art_scratch_busy();
// The interface's spare picture (768,000 bytes of PSRAM) lent to the screensaver as its scene cache
// while it runs (ui.cpp Spare; the ownership rules in core/spare_loan.h). spare_lend: the block if
// nothing else has it and bytes is exactly its size, else nullptr (then the screensaver allocates
// its own). spare_give_back: true if p was the lent block, now home again; false if p isn't it.
// spare_reclaim: after a stop, true if it was still out (a bug) and is now home. spare_refused:
// art claims refused during the current or last loan.
void *spare_lend(size_t bytes);
bool spare_give_back(void *p);
bool spare_reclaim();
bool spare_lent();
uint32_t spare_refused();
// The danger-cold icicles' block of PSRAM (their shapes and drawing scratch, about 14 KB; it was an
// 800 x 100 picture, 240,000 bytes, until 2026-11-21) exists now, and its size (0 when not).
bool icicles_held();
size_t icicles_bytes();
// Called between the few-KB pieces of a finished picture's copy into its place on screen, to give
// the screen's own PSRAM reads room (the panel waits a few microseconds).
void set_copy_pause(void (*pause)());

// For the simulator: open sheets the way a touch would, and scroll the open one's list.
// Voice: the badge recorder (docs/voice-notes/DESIGN.md 2.2), last so no other value moves. Sub: the
// substatus menu (Mike, 2026-11-26), after it for the same reason.
enum class Sheet { None, Status, Timer, Settings, TimeDate, Test, CleanScreen, Ringtone, Zambretti, Screensaver, Comfort, Chart, Note, Outside, Presence, Voice, Sub, Light };
void open_sheet(Sheet s, tc::Status timed = tc::Status::Private);
void scroll_sheet(int y);
void tap_gear();  // as a tap on the gear (Settings rolls down or up), for testing over serial
// For the simulator: the Zambretti demo with sample i chosen (0-25 the letters A-Z, then snow,
// danger heat, danger cold), by day or by night.
void zambretti_pick(int i, bool night);
// For the simulator: the calendar rolled down (at once) in a view with a day selected, or its editor
// for an event (edit_id 0: a new one on that day).
enum class CalView { Closed, Month, Week, Day, Edit, PickDate, PickTime, PickLength, PickRepeat, AskSeries };
void show_calendar(CalView v, int32_t day, uint32_t edit_id = 0);
// The last animation of the calendar or the Settings roll-down, for the panel's log (calendar spec:
// one under about 20 fps goes): serial counts them, frames is how many steps LVGL drew in ms.
struct AnimReport {
  uint32_t serial;
  const char *what;
  int frames;
  uint32_t ms;
};
AnimReport anim_report();

}  // namespace ui
