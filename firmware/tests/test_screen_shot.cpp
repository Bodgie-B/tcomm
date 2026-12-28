// Host tests for the upstairs screen picture's codec and part formats (Mike, 2026-12-15): TQ65's golden
// vector both ways, round trips of 800-wide images cut into parts, room() never letting a row overflow,
// bad codes and bodies, the payload's bytes and CRC, names, and the reserved message-id block. Build and
// run (Git Bash, from the firmware folder):
//   g++ -std=c++17 -O1 -Wall -Wextra -I tcomm/src tests/test_screen_shot.cpp
//       tcomm/src/core/*.cpp -o "$LOCALAPPDATA/tcomm/host/test_screen_shot.exe"
//   (one command; split here for reading)
#include "core/screen_shot.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "core/file_send.h"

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

typedef std::vector<uint16_t> Img;

static uint32_t g_rng = 12345;
static uint32_t rnd() {
  g_rng = g_rng * 1664525u + 1013904223u;
  return g_rng >> 8;
}

// Encodes rows [y0, y0 + rows) into one part's codes, up to cap bytes, as the controller does: a row only
// while room(). Checks a canary after the buffer for any overflow. Returns the rows taken.
static int encode_part(const Img &img, int w, int h, int y0, size_t cap, std::vector<uint8_t> &codes) {
  std::vector<uint8_t> buf(cap + 16, 0xA5);
  std::vector<uint16_t> prev(w);
  Tq65Enc e;
  e.begin(buf.data(), cap, (uint16_t)w, prev.data());
  int y = y0;
  while (y < h && e.room()) {
    e.feed_row(&img[(size_t)y * w]);
    y++;
  }
  CHECK(e.rows() == y - y0);
  CHECK(e.used() <= cap);
  for (size_t i = cap; i < buf.size(); i++)
    if (buf[i] != 0xA5) {
      CHECK(false);
      break;
    }
  codes.assign(buf.begin(), buf.begin() + e.used());
  return y - y0;
}

// Whole image in parts, each decoded alone and compared. Returns the number of parts.
static int round_trip(const Img &img, int w, int h, size_t cap) {
  int y = 0, parts = 0;
  bool ok = true;
  while (y < h) {
    std::vector<uint8_t> codes;
    int rows = encode_part(img, w, h, y, cap, codes);
    if (rows < 1) {
      ok = false;
      break;
    }
    std::vector<uint16_t> out((size_t)rows * w);
    if (!tq65_decode(codes.data(), codes.size(), (uint16_t)w, (uint16_t)rows, out.data())) ok = false;
    else if (memcmp(out.data(), &img[(size_t)y * w], out.size() * 2) != 0) ok = false;
    y += rows;
    parts++;
  }
  CHECK(ok);
  return parts;
}

static uint16_t rgb(int r, int g, int b) { return (uint16_t)((r << 11) | (g << 5) | b); }

static void test_golden() {
  const uint16_t px[18] = {0x0000, 0x0000, 0x0861, 0x0861, 0xF800, 0x1234, 0x0000, 0x0000, 0x0861,
                           0x0861, 0xF800, 0x07E0, 0x0841, 0x0841, 0x0841, 0x0841, 0x0842, 0x0000};
  const uint8_t gold[17] = {0xc1, 0xa3, 0x88, 0xc0, 0x9d, 0x89, 0xfe, 0x34, 0x12,
                            0xfc, 0x04, 0x76, 0xa3, 0x88, 0xc2, 0x6b, 0x00};
  uint8_t buf[64];
  uint16_t prev[6];
  Tq65Enc e;
  e.begin(buf, sizeof(buf), 6, prev);
  for (int r = 0; r < 3; r++) e.feed_row(px + r * 6);
  CHECK(e.rows() == 3);
  CHECK(e.used() == 17);
  CHECK(memcmp(buf, gold, 17) == 0);
  uint16_t out[18];
  CHECK(tq65_decode(gold, 17, 6, 3, out));
  CHECK(memcmp(out, px, sizeof(px)) == 0);
}

static void test_round_trips() {
  const int W = kShotW, H = kShotH;
  const size_t cap = kFilePayloadMax - kShotLineMax - kShotPartHead;
  Img flat((size_t)W * H, rgb(3, 20, 7));
  CHECK(round_trip(flat, W, H, cap) == 1);
  Img black((size_t)W * H, 0);
  CHECK(round_trip(black, W, H, cap) == 1);
  Img grad((size_t)W * H);
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) grad[(size_t)y * W + x] = rgb((x >> 5) & 31, (x + y) & 63, (y >> 4) & 31);
  round_trip(grad, W, H, cap);
  Img stripes((size_t)W * H);
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) stripes[(size_t)y * W + x] = ((x / 3) & 1) ? rgb(31, 0, 0) : rgb(0, 63, 31);
  CHECK(round_trip(stripes, W, H, cap) == 1);
  // vertical bars: every row equals the one above, so UP carries almost everything
  Img bars((size_t)W * H);
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) bars[(size_t)y * W + x] = rgb((x * 7) & 31, (x * 13) & 63, (x * 3) & 31);
  CHECK(round_trip(bars, W, H, cap) == 1);
  // noise: the worst case, 3 bytes a pixel (RAW), cut into parts at row ends
  Img noise((size_t)W * H);
  for (auto &p : noise) p = (uint16_t)rnd();
  int n = round_trip(noise, W, H, cap);
  CHECK(n > 1 && n <= kShotMaxParts);
  std::printf("noise: %d parts\n", n);
  // small noise steps (DIFF and LUMA)
  Img walk((size_t)W * H);
  int r = 16, g = 32, b = 16;
  for (auto &p : walk) {
    r = (r + (int)(rnd() % 5) - 2) & 31;
    g = (g + (int)(rnd() % 9) - 4) & 63;
    b = (b + (int)(rnd() % 5) - 2) & 31;
    p = rgb(r, g, b);
  }
  round_trip(walk, W, H, cap);
  // every extreme step between two pixels (wraps, LUMA edges, RAW)
  Img ext(W * 6);
  for (int y = 0; y < 6; y++)
    for (int x = 0; x < W; x++) ext[(size_t)y * W + x] = (uint16_t)(rnd() & 1 ? 0xFFFF : (rnd() & 1 ? 0 : rnd()));
  round_trip(ext, W, 6, cap);
  // a tiny cap: parts of a few rows, a row at a time, and part cuts that land mid-image
  CHECK(round_trip(noise, W, 40, (size_t)W * 3 * 2) == 20);
  CHECK(round_trip(noise, W, 40, (size_t)W * 3) == 40);
  // room() needs width * 3 bytes: a smaller cap takes no row at all
  uint8_t small[100];
  uint16_t prev[8];
  Tq65Enc e;
  e.begin(small, sizeof(small), 40, prev);
  CHECK(!e.room());
  e.begin(small, 120, 40, prev);
  CHECK(e.room());
  // the UP run is cut at 256 and at the row end, and a part's first row never uses it
  Img two((size_t)W * 2, rgb(1, 2, 3));
  for (int x = 0; x < W; x++) two[x] = two[W + x] = (uint16_t)(x * 37);
  round_trip(two, W, 2, cap);
}

static void test_bad_codes() {
  uint16_t out[64];
  const uint8_t ok1[] = {0xC3};                       // RUN 4 of px 0
  CHECK(tq65_decode(ok1, 1, 4, 1, out));
  const uint8_t reserved_fd[] = {0xFD};
  CHECK(!tq65_decode(reserved_fd, 1, 1, 1, out));
  const uint8_t reserved_ff[] = {0xFF};
  CHECK(!tq65_decode(reserved_ff, 1, 1, 1, out));
  const uint8_t too_long[] = {0xC4};                  // RUN 5 into a row of 4
  CHECK(!tq65_decode(too_long, 1, 4, 1, out));
  const uint8_t up_first[] = {0xFC, 0x03};            // UP on the first row
  CHECK(!tq65_decode(up_first, 2, 4, 1, out));
  const uint8_t up_cut[] = {0xC3, 0xFC};              // UP without its count
  CHECK(!tq65_decode(up_cut, 2, 4, 2, out));
  const uint8_t up_over[] = {0xC3, 0xFC, 0x04};       // UP 5 into a row of 4
  CHECK(!tq65_decode(up_over, 3, 4, 2, out));
  const uint8_t up_ok[] = {0xC3, 0xFC, 0x03};
  CHECK(tq65_decode(up_ok, 3, 4, 2, out));
  CHECK(!tq65_decode(ok1, 1, 4, 2, out));             // body ends early (second row missing)
  const uint8_t extra[] = {0xC3, 0x00};
  CHECK(!tq65_decode(extra, 2, 4, 1, out));           // bytes left over
  const uint8_t raw_cut[] = {0xFE, 0x34};
  CHECK(!tq65_decode(raw_cut, 2, 1, 1, out));
  const uint8_t luma_cut[] = {0x90};
  CHECK(!tq65_decode(luma_cut, 1, 1, 1, out));
  CHECK(!tq65_decode(nullptr, 0, 4, 1, out));
  CHECK(!tq65_decode(ok1, 1, 0, 1, out));
  CHECK(!tq65_decode(ok1, 1, 4, 0, out));
  CHECK(!tq65_decode(ok1, 0, 4, 1, out));
}

static void test_payload() {
  // The golden image as one part: id 0x1234 = 4660, part 2, the last one.
  const uint8_t codes[17] = {0xc1, 0xa3, 0x88, 0xc0, 0x9d, 0x89, 0xfe, 0x34, 0x12,
                             0xfc, 0x04, 0x76, 0xa3, 0x88, 0xc2, 0x6b, 0x00};
  std::vector<uint8_t> mem(512, 0xEE);
  memcpy(&mem[kShotLineMax + kShotPartHead], codes, sizeof(codes));
  ShotPart p = {6, 3, 0, 3, 4660, 2, kShotLast};
  size_t n = shot_payload_finish(mem.data(), mem.size(), p, sizeof(codes));
  const std::string line = "TCFILE1 shot-4660-2.tq 33 7457a8da\n";  // 33 = 16 + 17; CRC from zlib.crc32
  CHECK(n == line.size() + 33);
  CHECK(memcmp(mem.data(), line.data(), line.size()) == 0);
  const uint8_t *b = mem.data() + line.size();
  const uint8_t head[16] = {'T', 'Q', 1, 1, 6, 0, 3, 0, 0, 0, 3, 0, 0x34, 0x12, 2, 1};
  CHECK(memcmp(b, head, 16) == 0);
  CHECK(memcmp(b + 16, codes, 17) == 0);
  CHECK(crc32_ieee(b, 33) == 0x7457a8dau);
  // Flags: the sheet, screensaver and automatic bits go through; the rest are cleared.
  memcpy(&mem[kShotLineMax + kShotPartHead], codes, sizeof(codes));
  p.flags = (uint8_t)(kShotLast | kShotSheet | kShotSaver | kShotAuto | 0xF0);
  n = shot_payload_finish(mem.data(), mem.size(), p, sizeof(codes));
  CHECK(n > 0 && mem[line.size() + 15] == 15);
  // Errors: no room, bad ids, parts and sizes.
  CHECK(shot_payload_finish(mem.data(), kShotLineMax + kShotPartHead + sizeof(codes) - 1, p, sizeof(codes)) == 0);
  CHECK(shot_payload_finish(mem.data(), 100, p, 100) == 0);
  ShotPart bad = p;
  bad.id = 0;
  CHECK(shot_payload_finish(mem.data(), mem.size(), bad, 17) == 0);
  bad = p;
  bad.k = 0;
  CHECK(shot_payload_finish(mem.data(), mem.size(), bad, 17) == 0);
  bad.k = 25;
  CHECK(shot_payload_finish(mem.data(), mem.size(), bad, 17) == 0);
  bad = p;
  bad.rows = 0;
  CHECK(shot_payload_finish(mem.data(), mem.size(), bad, 17) == 0);
  CHECK(shot_payload_finish(nullptr, 512, p, 17) == 0);

  // The largest part: the longest name, a full-size body filling the payload space to the byte.
  const size_t cap = kFilePayloadMax;
  std::vector<uint8_t> big(cap, 0);
  const size_t code_len = cap - kShotLineMax - kShotPartHead;
  for (size_t i = 0; i < code_len; i++) big[kShotLineMax + kShotPartHead + i] = (uint8_t)(i * 7);
  ShotPart q = {800, 480, 456, 24, 65535, 24, kShotLast};
  n = shot_payload_finish(big.data(), cap, q, code_len);
  const std::string l2 = "TCFILE1 shot-65535-24.tq 60387 ";
  CHECK(n > 0 && n <= cap);
  CHECK(memcmp(big.data(), l2.data(), l2.size()) == 0);
  CHECK(big[l2.size() + 8] == '\n');
  const size_t ll = l2.size() + 9;
  CHECK(n == ll + 16 + code_len);
  char want[9];
  snprintf(want, sizeof(want), "%08lx", (unsigned long)crc32_ieee(&big[ll], n - ll));
  CHECK(memcmp(&big[l2.size()], want, 8) == 0);
  CHECK(ll <= kShotLineMax);
  // One byte too many does not fit.
  CHECK(shot_payload_finish(big.data(), cap, q, code_len + 1) == 0);

  // The error payload.
  std::vector<uint8_t> e(128, 0);
  n = shot_err_payload(e.data(), e.size(), 4660, "nomem");
  const std::string el = "TCFILE1 shot-4660-err.txt 5 e8e30310\n";
  CHECK(n == el.size() + 5);
  CHECK(memcmp(e.data(), el.data(), el.size()) == 0);
  CHECK(memcmp(e.data() + el.size(), "nomem", 5) == 0);
  CHECK(shot_err_payload(e.data(), e.size(), 0, "nomem") == 0);
  CHECK(shot_err_payload(e.data(), e.size(), 5, "") == 0);
  CHECK(shot_err_payload(e.data(), e.size(), 5, nullptr) == 0);
  CHECK(shot_err_payload(e.data(), 20, 5, "render") == 0);
}

static void test_names() {
  char nm[40];
  CHECK(shot_part_name(nm, sizeof(nm), 65535, 24) == 16 && std::string(nm) == "shot-65535-24.tq");
  CHECK(shot_part_name(nm, sizeof(nm), 1, 1) == 11 && std::string(nm) == "shot-1-1.tq");
  CHECK(shot_part_name(nm, 17, 65535, 24) == 16);
  CHECK(shot_part_name(nm, 16, 65535, 24) == 0);  // no room for the end byte
  CHECK(shot_part_name(nm, sizeof(nm), 0, 1) == 0);
  CHECK(shot_part_name(nm, sizeof(nm), 7, 0) == 0);
  CHECK(shot_part_name(nm, sizeof(nm), 7, 25) == 0);
  CHECK(shot_part_name(nullptr, 40, 7, 1) == 0);
  CHECK(shot_err_name(nm, sizeof(nm), 65535) == 18 && std::string(nm) == "shot-65535-err.txt");
  CHECK(shot_err_name(nm, 18, 65535) == 0);
  CHECK(shot_err_name(nm, 19, 65535) == 18);
  CHECK(shot_err_name(nm, sizeof(nm), 0) == 0);
  CHECK(kShotLineMax >= 40);  // the longest line, "TCFILE1 shot-65535-24.tq 60435 ffffffff\n", is 40
}

static void test_msg() {
  CHECK(!shot_msg(0x5C5BFFFFu));
  CHECK(shot_msg(0x5C5C0000u));
  CHECK(shot_msg(0x5C5CFFFFu));
  CHECK(!shot_msg(0x5C5D0000u));
  CHECK(!shot_msg(0));
  CHECK(!shot_msg(0xFFFFFFFFu));
  CHECK(shot_msg_id(0x5C5C0000u) == 0);
  CHECK(shot_msg_id(0x5C5C0001u) == 1);
  CHECK(shot_msg_id(0x5C5CFFFFu) == 65535);
  CHECK(shot_msg_id(kShotMsgBase + 1234u) == 1234);
  CHECK(kShotMsgBase + 1u == 1549533185u);  // what the Pi sends for R = 1
}

int main() {
  test_golden();
  test_round_trips();
  test_bad_codes();
  test_payload();
  test_names();
  test_msg();
  std::printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
