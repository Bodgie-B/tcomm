// A file from the panel to the Pi over the voice link. See file_send.h.
#include "file_send.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace tc {

// ---------------------------------------------------------------------------------------------
// The payload

uint32_t crc32_ieee(const uint8_t *d, size_t n, uint32_t crc) {
  // Four bits at a time (a 16-entry table): small, and about 1 ms for the largest payload on the panel.
  static const uint32_t kNib[16] = {0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u,
                                    0x4DB26158u, 0x5005713Cu, 0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
                                    0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};
  crc = ~crc;
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    crc = (crc >> 4) ^ kNib[crc & 15u];
    crc = (crc >> 4) ^ kNib[crc & 15u];
  }
  return ~crc;
}

static bool name_ok(const char *name) {
  if (!name || !*name) return false;
  size_t n = strlen(name);
  if (n > kFileNameMax) return false;
  for (size_t i = 0; i < n; i++)
    if ((uint8_t)name[i] <= 0x20 || (uint8_t)name[i] > 0x7E) return false;
  return true;
}

size_t file_header(char *out, size_t cap, const char *name, size_t len, uint32_t crc) {
  if (!out || !name_ok(name)) return 0;
  int n = snprintf(out, cap, "TCFILE1 %s %lu %08lx\n", name, (unsigned long)len, (unsigned long)crc);
  return (n > 0 && (size_t)n < cap) ? (size_t)n : 0;
}

size_t file_payload_bound(const char *name, size_t size) {
  char h[80];
  size_t hl = file_header(h, sizeof(h), name, size, 0);
  if (!hl) return 0;
  size_t b = hl + size;
  return b > kFilePayloadMax || b < size ? kFilePayloadMax : b;
}

bool file_payload_build(const char *name, size_t size, FileSource &src, uint8_t *out, size_t cap, FilePayload &p) {
  p = FilePayload();
  if (!out) return false;
  if (cap > kFilePayloadMax) cap = kFilePayloadMax;
  // The header is written last, once the CRC is known: the body goes after the longest header it can
  // have (file_len is never more than size or cap), and moves up to the real header's end at the finish.
  // What fits is judged with that length; with the real cap a cut file still sends more than 10,000
  // bytes, so the header's number has as many digits as cap's and the judgement is exact.
  char hdr[80];
  const size_t hmax = file_header(hdr, sizeof(hdr), name, size < cap ? size : cap, 0);
  if (!hmax || hmax >= cap) return false;
  uint8_t *body = out + hmax;
  const size_t room = cap - hmax;
  size_t blen = 0;
  if (size <= room) {
    if (size && src.read_at(0, body, size) != size) return false;
    blen = size;
  } else {
    // Too big (Mike, 2026-12-10): the CSV header row, then the newest whole lines that fit.
    size_t first = size < kFileHeadRowMax ? size : kFileHeadRowMax;
    if (first > room) first = room;
    const size_t got = src.read_at(0, body, first);
    size_t hr = 0;
    while (hr < got && body[hr] != '\n') hr++;
    if (hr >= got) return false;  // no line end in the first line: not a CSV file this can cut
    hr++;                          // the header row with its line end
    if (hr >= room) return false;
    const size_t lroom = room - hr;
    const size_t start = size - lroom;  // more than hr, since size > room
    uint8_t *lines = body + hr;
    // One byte more in front, to see whether `start` begins a line. It lands on the header row's own
    // line end, which is put back.
    if (src.read_at(start - 1, lines - 1, lroom + 1) != lroom + 1) return false;
    const bool at_line = lines[-1] == '\n';
    lines[-1] = '\n';
    size_t skip = 0;
    if (!at_line) {  // a line cut at its front: drop it
      while (skip < lroom && lines[skip] != '\n') skip++;
      if (skip < lroom) skip++;
    }
    memmove(lines, lines + skip, lroom - skip);
    blen = hr + lroom - skip;
    p.trimmed = true;
  }
  p.file_len = blen;
  p.crc = crc32_ieee(body, blen);
  for (size_t i = 0; i < blen; i++) p.lines += body[i] == '\n' ? 1u : 0u;
  const size_t hl = file_header(hdr, sizeof(hdr), name, blen, p.crc);
  if (!hl || hl > hmax) return false;
  memmove(out + hl, body, blen);
  memcpy(out, hdr, hl);
  p.len = hl + blen;
  return true;
}

uint8_t *file_rec_area(VoiceRec *r) {
  if (!r || !r->chunks) return nullptr;
  return (uint8_t *)r->chunks + offsetof(VoiceChunk, data);
}

int file_rec_spread(VoiceRec *r, size_t len) {
  static_assert(sizeof(VoiceChunk) >= offsetof(VoiceChunk, data) + kVoiceChunkBytes, "a chunk holds 237 bytes");
  uint8_t *area = file_rec_area(r);
  if (!area || len == 0 || len > file_rec_area_cap(r)) return 0;
  const int n = file_chunks(len);
  // Chunk i's piece starts at area + i x 237 and goes to area + i x sizeof(VoiceChunk): never earlier.
  // Moving the last piece first, each move lands at or past the end of every piece still to move.
  for (int i = n - 1; i >= 0; i--) {
    const size_t at = (size_t)i * kVoiceChunkBytes;
    const size_t k = len - at < kVoiceChunkBytes ? len - at : kVoiceChunkBytes;
    memmove(r->chunks[i].data, area + at, k);
  }
  for (int i = 0; i < n; i++) {
    const size_t at = (size_t)i * kVoiceChunkBytes;
    VoiceChunk &c = r->chunks[i];
    c.pred = 0;  // mu-law: pred and step 0 on the wire
    c.step = 0;
    c.len = (uint8_t)(len - at < kVoiceChunkBytes ? len - at : kVoiceChunkBytes);
  }
  return n;
}

// ---------------------------------------------------------------------------------------------
// FileTx

void FileTx::start(VoiceRec *rec, uint32_t now, VoiceLink &l) {
  rec_ = rec;
  phase_ = FileTxPhase::Sending;
  err_ = VoiceErr::None;
  xfer_ = rec ? rec->xfer : 0;
  n_ = rec ? rec->max_chunks : 0;
  end_refused_ = 0;
  refused_ = 0;
  stats_ = VoiceTx::Stats();
  if (rec) {
    rec->chunks_ready.store(n_, std::memory_order_release);
    rec->first_sent.store(0, std::memory_order_release);
    rec->speech.store(true, std::memory_order_release);  // never "silent" at the Pi
  }
  tx_.start(rec, VoicePurpose::Dictation, rec ? rec->to : (uint8_t)kSenderGateway, -1, now, l);
  if (tx_.phase() == VoiceTxPhase::Failed) finish(FileTxPhase::Failed, tx_.err());
}

bool FileTx::send_data(int idx, VoiceLink &l) {
  const VoiceChunk &c = rec_->chunks[idx];
  VoiceMsg m;
  m.type = VType::Data;
  m.sender = rec_->sender;
  m.floor = rec_->floor;
  m.seq = rec_->seq.fetch_add(1);
  m.u.data.xfer = rec_->xfer;
  m.u.data.idx = (uint8_t)idx;
  m.u.data.pred = 0;
  m.u.data.step = 0;
  m.u.data.len = c.len;
  memcpy(m.u.data.data, c.data, c.len);
  uint8_t buf[kMaxMsg];
  size_t n = voice_encode(m, buf, sizeof(buf));
  return n && l.voice_send(rec_->to, buf, n);
}

bool FileTx::send_end(VoiceLink &l) {
  VoiceMsg m;
  m.type = VType::End;
  m.sender = rec_->sender;
  m.floor = rec_->floor;
  m.seq = rec_->seq.fetch_add(1);
  m.u.end.xfer = rec_->xfer;
  m.u.end.n_chunks = n_;
  m.u.end.n_samples = rec_->n_samples.load(std::memory_order_acquire);
  m.u.end.speech = 1;
  uint8_t buf[kVoiceEndLen];
  size_t n = voice_encode(m, buf, sizeof(buf));
  return n && l.voice_send(rec_->to, buf, n);
}

void FileTx::finish(FileTxPhase p, VoiceErr e) {
  stats_ = tx_.stats();
  phase_ = p;
  err_ = e;
  tx_.forget_rec();
  tx_.reset();  // VOICE_ABORTs still owed go on from tick
}

void FileTx::tick(uint32_t now, VoiceLink &l) {
  tx_.tick(now, l);
  if (phase_ != FileTxPhase::Sending || !rec_) return;
  switch (tx_.phase()) {
    case VoiceTxPhase::Stream:
    case VoiceTxPhase::Ending: {
      // First sends only once the C6 has answered the BEGIN, strictly in order, none 32 or more past base.
      uint8_t fs = rec_->first_sent.load(std::memory_order_acquire);
      int budget = kFileFirstPerTick;
      while (fs < n_ && budget > 0 && voice_in_window(fs, rec_->base.load(std::memory_order_acquire))) {
        if (!send_data(fs, l)) {  // refused by the radio (its air cap): the next tick tries again
          refused_++;
          break;
        }
        rec_->first_ms[fs] = now;
        fs++;
        rec_->first_sent.store(fs, std::memory_order_release);
        budget--;
      }
      if (fs == n_ && !rec_->end_sent.load(std::memory_order_acquire)) {
        bool ok = send_end(l);
        if (ok || ++end_refused_ >= kFileEndTries) {
          rec_->end_sent.store(true, std::memory_order_release);
          rec_->done.store(true, std::memory_order_release);  // VoiceTx resends END from here on
        }
      }
      break;
    }
    case VoiceTxPhase::WaitText:  // VOICE_ACK state 2: the C6 has every chunk and END; no text comes for a file
      finish(FileTxPhase::Done, VoiceErr::None);
      break;
    case VoiceTxPhase::Failed:
      finish(FileTxPhase::Failed, tx_.err());
      break;
    default:
      break;
  }
}

void FileTx::cancel(VoiceAbort why, uint32_t now, VoiceLink &l) {
  if (phase_ != FileTxPhase::Sending) return;
  tx_.cancel(why, now, l);
  finish(FileTxPhase::Failed, VoiceErr::None);
}

void FileTx::reset() {
  rec_ = nullptr;
  phase_ = FileTxPhase::Idle;
  err_ = VoiceErr::None;
}

}  // namespace tc
