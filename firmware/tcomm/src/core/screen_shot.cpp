// The upstairs screen as a picture: the TQ65 codec and the part formats. See screen_shot.h.
#include "screen_shot.h"
#include <stdio.h>
#include <string.h>
#include "file_send.h"

namespace tc {

static inline unsigned hash565(uint16_t p) {
  return (unsigned)((((p >> 11) * 3) + (((p >> 5) & 63) * 5) + ((p & 31) * 7)) & 63);
}

// ---------------------------------------------------------------------------------------------
// The encoder

void Tq65Enc::begin(uint8_t *out, size_t cap, uint16_t w, uint16_t *prev) {
  out_ = out;
  cap_ = cap;
  n_ = 0;
  w_ = w;
  px_ = 0;
  prev_ = prev;
  memset(idx_, 0, sizeof(idx_));
  rows_ = 0;
}

bool Tq65Enc::room() const { return out_ && cap_ >= n_ && (cap_ - n_) >= (size_t)w_ * 3; }

void Tq65Enc::feed_row(const uint16_t *px) {
  if (!room() || !px || !prev_) return;
  const bool has_up = rows_ > 0;
  uint16_t cur = px_;
  unsigned x = 0;
  while (x < w_) {
    const uint16_t p = px[x];
    unsigned lu = 0;
    if (has_up)
      while (x + lu < w_ && lu < 256 && px[x + lu] == prev_[x + lu]) lu++;
    unsigned ll = 0;
    while (x + ll < w_ && ll < 60 && px[x + ll] == cur) ll++;
    if (lu >= 2 && lu >= ll) {
      out_[n_++] = 0xFC;
      out_[n_++] = (uint8_t)(lu - 1);
      x += lu;
      cur = px[x - 1];
    } else if (ll >= 1) {
      out_[n_++] = (uint8_t)(0xC0 + ll - 1);
      x += ll;  // cur is already that pixel
    } else {
      const unsigned h = hash565(p);
      if (idx_[h] == p) {
        out_[n_++] = (uint8_t)h;
      } else {
        const int dr = (int)((((p >> 11) - (cur >> 11) + 16) & 31)) - 16;
        const int dg = (int)((((((p >> 5) & 63) - ((cur >> 5) & 63)) + 32) & 63)) - 32;
        const int db = (int)((((p & 31) - (cur & 31) + 16) & 31)) - 16;
        if (dr >= -2 && dr <= 1 && dg >= -2 && dg <= 1 && db >= -2 && db <= 1) {
          out_[n_++] = (uint8_t)(0x40 | ((dr + 2) << 4) | ((dg + 2) << 2) | (db + 2));
        } else {
          const int hg = dg >> 1;  // floor
          const int er = dr - hg, eb = db - hg;
          if (er >= -8 && er <= 7 && eb >= -8 && eb <= 7) {
            out_[n_++] = (uint8_t)(0x80 | (dg + 32));
            out_[n_++] = (uint8_t)(((er + 8) << 4) | (eb + 8));
          } else {
            out_[n_++] = 0xFE;
            out_[n_++] = (uint8_t)(p & 0xFF);
            out_[n_++] = (uint8_t)(p >> 8);
          }
        }
      }
      cur = p;
      x++;
    }
    idx_[hash565(cur)] = cur;
  }
  px_ = cur;
  memcpy(prev_, px, (size_t)w_ * sizeof(uint16_t));
  rows_++;
}

// ---------------------------------------------------------------------------------------------
// The decoder

bool tq65_decode(const uint8_t *c, size_t n, uint16_t w, uint16_t rows, uint16_t *out) {
  if (!c || !out || w == 0 || rows == 0) return false;
  uint16_t idx[64];
  memset(idx, 0, sizeof(idx));
  uint16_t px = 0;
  size_t i = 0;
  for (unsigned y = 0; y < rows; y++) {
    uint16_t *row = out + (size_t)y * w;
    const uint16_t *up = y ? row - w : nullptr;
    unsigned x = 0;
    while (x < w) {
      if (i >= n) return false;
      const uint8_t b = c[i++];
      unsigned cnt = 1;
      if (b < 0x40) {
        px = idx[b & 63];
      } else if (b < 0x80) {
        const int r = (int)(((px >> 11) + ((b >> 4) & 3) - 2) & 31);
        const int g = (int)((((px >> 5) & 63) + ((b >> 2) & 3) - 2) & 63);
        const int bl = (int)(((px & 31) + (b & 3) - 2) & 31);
        px = (uint16_t)((r << 11) | (g << 5) | bl);
      } else if (b < 0xC0) {
        if (i >= n) return false;
        const int cb = c[i++];
        const int dg = (int)(b & 63) - 32;
        const int h = dg >> 1;
        const int r = (int)((((px >> 11) + h + (cb >> 4) - 8) & 31));
        const int g = (int)((((px >> 5) & 63) + dg) & 63);
        const int bl = (int)((((px & 31) + h + (cb & 15) - 8) & 31));
        px = (uint16_t)((r << 11) | (g << 5) | bl);
      } else if (b <= 0xFB) {
        cnt = (unsigned)(b & 63) + 1;
        if (x + cnt > w) return false;
        for (unsigned k = 0; k < cnt; k++) row[x + k] = px;
        x += cnt;
        idx[hash565(px)] = px;
        continue;
      } else if (b == 0xFC) {
        if (!up || i >= n) return false;
        cnt = (unsigned)c[i++] + 1;
        if (x + cnt > w) return false;
        for (unsigned k = 0; k < cnt; k++) row[x + k] = up[x + k];
        px = row[x + cnt - 1];
        x += cnt;
        idx[hash565(px)] = px;
        continue;
      } else if (b == 0xFE) {
        if (i + 2 > n) return false;
        px = (uint16_t)(c[i] | (c[i + 1] << 8));
        i += 2;
      } else {
        return false;  // 0xFD, 0xFF
      }
      row[x++] = px;
      idx[hash565(px)] = px;
    }
  }
  return i == n;
}

// ---------------------------------------------------------------------------------------------
// Names and payloads

size_t shot_part_name(char *out, size_t cap, uint16_t id, int k) {
  if (!out || id == 0 || k < 1 || k > kShotMaxParts) return 0;
  int n = snprintf(out, cap, "shot-%u-%d.tq", (unsigned)id, k);
  return (n > 0 && (size_t)n < cap) ? (size_t)n : 0;
}

size_t shot_err_name(char *out, size_t cap, uint16_t id) {
  if (!out || id == 0) return 0;
  int n = snprintf(out, cap, "shot-%u-err.txt", (unsigned)id);
  return (n > 0 && (size_t)n < cap) ? (size_t)n : 0;
}

static inline void put16(uint8_t *d, uint16_t v) {
  d[0] = (uint8_t)(v & 0xFF);
  d[1] = (uint8_t)(v >> 8);
}

size_t shot_payload_finish(uint8_t *area, size_t cap, const ShotPart &p, size_t code_len) {
  if (!area || p.id == 0 || p.k < 1 || p.k > kShotMaxParts || p.w == 0 || p.h == 0 || p.rows == 0) return 0;
  if (code_len > cap || cap < kShotLineMax + kShotPartHead + code_len) return 0;
  uint8_t *body = area + kShotLineMax;
  const size_t body_len = kShotPartHead + code_len;
  body[0] = 'T';
  body[1] = 'Q';
  body[2] = 1;
  body[3] = 1;
  put16(body + 4, p.w);
  put16(body + 6, p.h);
  put16(body + 8, p.y0);
  put16(body + 10, p.rows);
  put16(body + 12, p.id);
  body[14] = p.k;
  body[15] = (uint8_t)(p.flags & 15);
  char name[24];
  if (!shot_part_name(name, sizeof(name), p.id, p.k)) return 0;
  char line[kShotLineMax];
  const size_t ll = file_header(line, sizeof(line), name, body_len, crc32_ieee(body, body_len));
  if (!ll || ll > kShotLineMax || ll + body_len > cap) return 0;
  memmove(area + ll, body, body_len);
  memcpy(area, line, ll);
  return ll + body_len;
}

size_t shot_err_payload(uint8_t *area, size_t cap, uint16_t id, const char *word) {
  if (!area || !word) return 0;
  const size_t wl = strlen(word);
  char name[24];
  if (wl == 0 || wl > 16 || !shot_err_name(name, sizeof(name), id)) return 0;
  char line[kShotLineMax];
  const size_t ll = file_header(line, sizeof(line), name, wl, crc32_ieee((const uint8_t *)word, wl));
  if (!ll || ll + wl > cap) return 0;
  memcpy(area, line, ll);
  memcpy(area + ll, word, wl);
  return ll + wl;
}

}  // namespace tc
