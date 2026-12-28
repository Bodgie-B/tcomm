// The upstairs screen as a picture on Mike's phone (Mike, 2026-12-15): the panel draws its main screen
// off-screen in bands, packs the rows with TQ65 (below) and sends the picture as files over the voice
// link (core/file_send.h, the comfort.csv route). Plain C++, host-tested (tests/test_screen_shot.cpp).
//
// The request is not a text: it is a "Got it from a phone" for a reserved message id (kShotMsgBase + R),
// so it can never supersede an upstairs dictation's text. Parts are files named shot-<R>-<K>.tq, each
// "TCFILE1 <name> <len> <crc32>\n" and then a body of a 16-byte part head and the TQ65 codes:
//   0  2  "TQ"          8  2  y0, the first row in this part
//   2  1  version 1     10 2  rows in this part (1 or more)
//   3  1  format 1      12 2  R, the picture's id
//   4  2  width (800)   14 1  K, the part number (1-24)
//   6  2  height (480)  15 1  flags: bit0 last part, bit1 a sheet was open and left out,
//                                    bit2 the screensaver was running when the part was drawn
//                                    bit3 an automatic picture, nobody asked (Mike, 2026-12-16)
// (all little-endian). Parts cover the rows in order with no gaps, and each decodes on its own, so a
// lost part loses only its rows. An error goes as shot-<R>-err.txt with one word: nomem, render, toomany.
//
// TQ65 is QOI-like, for RGB565 pixels (r 5 bits, g 6, b 5), with an "up" run. State, reset at the start of
// every part: px = 0, index[64] = 0, no row above. hash(p) = (r*3 + g*5 + b*7) & 63. After EVERY op
// px = the last pixel it made and index[hash(px)] = px. No op crosses the end of a row.
//   0x00-0x3F  INDEX  one pixel = index[byte & 63]
//   0x40-0x7F  DIFF   dr, dg, db = 2 bits each minus 2 (-2..1), wrapped from px
//   0x80-0xBF  LUMA   +1 byte c: dg = (byte & 63) - 32; h = floor(dg / 2); dr = h + (c >> 4) - 8;
//                     db = h + (c & 15) - 8, wrapped from px
//   0xC0-0xFB  RUN    (byte & 63) + 1 pixels equal to px (1-60)
//   0xFC       UP     +1 byte n: n + 1 pixels (1-256) copied from the row above (not on a part's first row)
//   0xFE       RAW    +2 bytes: one pixel, u16 little-endian
//   0xFD, 0xFF reserved (error)
// The encoder's greedy order is normative, so the Python side makes identical bytes: Lu = pixels equal to
// the row above from x (at most 256, not past the row end, 0 on a part's first row); Ll = pixels equal to
// px (at most 60, not past the row end). Lu >= 2 and Lu >= Ll: UP. Else Ll >= 1: RUN. Else INDEX if it
// holds the pixel, else DIFF if all three wrapped differences fit, else LUMA if they fit, else RAW.
// Worst case is 3 bytes a pixel, so a part takes a row only while room is left for width * 3 more.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace tc {

// ---- The request's message id ----
constexpr uint32_t kShotMsgBase = 0x5C5C0000u;
// The whole block 0x5C5C0000-0x5C5CFFFF is reserved for picture requests (message ids skip it).
inline bool shot_msg(uint32_t m) { return (m >> 16) == 0x5C5Cu; }
// R, the picture's id; 0 = not a valid request.
inline uint16_t shot_msg_id(uint32_t m) { return (uint16_t)(m & 0xFFFFu); }

constexpr int kShotW = 800, kShotH = 480;
constexpr int kShotMaxParts = 24;
constexpr size_t kShotPartHead = 16;
constexpr size_t kShotLineMax = 48;  // room kept for the TCFILE1 line in front of the body
enum ShotFlag : uint8_t { kShotLast = 1, kShotSheet = 2, kShotSaver = 4, kShotAuto = 8 };

struct ShotPart {
  uint16_t w, h, y0, rows, id;
  uint8_t k, flags;
};

class Tq65Enc {
 public:
  // out: where the codes go (cap bytes); prev: scratch of w pixels (the row above). Resets all state.
  void begin(uint8_t *out, size_t cap, uint16_t w, uint16_t *prev);
  bool room() const;                 // cap - used >= w * 3: another row can't overflow
  void feed_row(const uint16_t *px); // only when room(); a row that doesn't fit is ignored
  size_t used() const { return n_; }
  int rows() const { return rows_; }

 private:
  uint8_t *out_ = nullptr;
  size_t cap_ = 0, n_ = 0;
  uint16_t w_ = 0, px_ = 0;
  uint16_t *prev_ = nullptr;
  uint16_t idx_[64];
  int rows_ = 0;
};

// Decodes one part's codes (w x rows) into out (w * rows pixels). False on any error: a reserved op, a
// run past a row end, an UP on the first row, or a body that ends early or has bytes left over.
bool tq65_decode(const uint8_t *codes, size_t n, uint16_t w, uint16_t rows, uint16_t *out);

// "shot-<R>-<K>.tq" and "shot-<R>-err.txt"; the length, or 0 if cap is too small or the numbers are out
// of range (R 1-65535, K 1-24).
size_t shot_part_name(char *out, size_t cap, uint16_t id, int k);
size_t shot_err_name(char *out, size_t cap, uint16_t id);

// area: the start of the payload space (file_rec_area), cap its size. The body was built at
// area + kShotLineMax: 16 bytes of head space, then the codes (code_len bytes). Writes the part head, the
// TCFILE1 line at area, moves the body up behind it (memmove) and returns the payload's length (0 on error).
// The CRC is crc32_ieee over the body; the line is file_header (file_send.h).
size_t shot_payload_finish(uint8_t *area, size_t cap, const ShotPart &p, size_t code_len);
// The error payload at area: the TCFILE1 line and the word. Its length (0 on error).
size_t shot_err_payload(uint8_t *area, size_t cap, uint16_t id, const char *word);

}  // namespace tc
