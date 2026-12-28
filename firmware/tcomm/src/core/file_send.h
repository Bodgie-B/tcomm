// A file from the panel to the Pi over the voice link (Mike, 2026-12-10: comfort.csv, so the comfort
// chart can be drawn on the PC without taking the SD card out). Plain C++, host-tested
// (tests/test_core.cpp).
//
// Why the voice link: panel Wi-Fi would add about 150 KB of code, copied into PSRAM, the tightest
// resource with the screensaver running (docs/memory-audit-2026-11-12.md), and the C6 can't be
// re-flashed remotely. A mu-law upload already carries any bytes: one byte a "sample", the C6 passes
// each chunk to the Pi in base64 unchanged, pred and step 0. So a file goes as an ordinary
// Dictation upload with these differences, which the Pi's stt service knows:
//   - xfer 200-255 (cycling); voice recordings keep 1-199, so the two never share a number;
//   - codec mu-law (VoiceCodec::Mulaw, 1 on the wire) and chunk_samples 237, every chunk full but the last;
//   - the bytes are a header line, then the file:
//       "TCFILE1 comfort.csv <file_len> <crc32 as 8 lowercase hex>\n" and exactly file_len bytes.
//     The CRC is the standard IEEE one (zlib.crc32). When header and file are more than 255 x 237
//     bytes, the file's first line (the CSV header row) and the newest whole lines that fit are sent,
//     and file_len and the CRC describe what was sent;
//   - END: n_chunks and n_samples (the payload's bytes) exact, speech 1 (the Pi never calls it silence);
//   - no VOICE_TEXT is waited for: VOICE_ACK state 2 (the C6 has every chunk and END) is the end.
//
// FileTx reuses VoiceTx for everything after the first sends (BEGIN and its resends, the ACK window,
// the resend rounds and probe, END's resends, the stall and give-up times, the ABORT sends), and
// makes the first sends itself from the main loop, in order and inside the window, as the mic task
// does for a recording. The payload sits in a VoiceRec's chunks, so VoiceTx resends from it as it does
// from a clip.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "voice_proto.h"
#include "voice_tx.h"

namespace tc {

// ---- xfer numbers (shared with the Pi's stt service) ----
constexpr uint8_t kVoiceXferMax = 199;  // ordinary recordings: 1-199
constexpr uint8_t kFileXferMin = 200;   // files: 200-255
constexpr uint8_t kFileXferMax = 255;
inline bool file_xfer(uint8_t x) { return x >= kFileXferMin; }
// The xfer after `last` in each range (anything outside the range starts it again).
inline uint8_t voice_xfer_after(uint8_t last) {
  return (last >= 1 && last < kVoiceXferMax) ? (uint8_t)(last + 1) : (uint8_t)1;
}
inline uint8_t file_xfer_after(uint8_t last) {
  return (last >= kFileXferMin && last < kFileXferMax) ? (uint8_t)(last + 1) : kFileXferMin;
}

// ---- The payload ----
constexpr size_t kFilePayloadMax = (size_t)kVoiceMaxChunks * kVoiceChunkBytes;  // 60,435 bytes
constexpr size_t kFileNameMax = 32;      // printable, no spaces
constexpr size_t kFileHeadRowMax = 1024; // the CSV header row, when the file has to be cut
constexpr const char *kComfortSendName = "comfort.csv";

// The standard CRC-32 (IEEE 802.3, reflected, as zlib.crc32). crc: the value so far, to go on with.
uint32_t crc32_ieee(const uint8_t *d, size_t n, uint32_t crc = 0);
// "TCFILE1 <name> <len> <crc>\n" into out; its length, or 0 if name is unusable or out too small.
size_t file_header(char *out, size_t cap, const char *name, size_t len, uint32_t crc);

// Where the file's bytes come from (Platform::read_file_part on the panel).
class FileSource {
 public:
  virtual ~FileSource() {}
  // Up to n bytes from offset off into out; the bytes read.
  virtual size_t read_at(size_t off, uint8_t *out, size_t n) = 0;
};

struct FilePayload {
  size_t len;        // header line + file bytes
  size_t file_len;   // the file bytes sent
  uint32_t crc;      // of those
  bool trimmed;      // the file did not fit: its header row and newest lines only
  uint32_t lines;    // line ends in what was sent (the header row's included)
};

// The most bytes the payload of a file of `size` bytes can need (header included), at most kFilePayloadMax.
size_t file_payload_bound(const char *name, size_t size);
// Builds the payload of `name` (size bytes, read through src) into out[0, cap), cap at most
// kFilePayloadMax. False if the name is unusable, a read comes up short, or the file has to be cut
// and its first line (up to kFileHeadRowMax) has no line end or doesn't leave room for anything.
// out is also the scratch space: nothing else is allocated.
bool file_payload_build(const char *name, size_t size, FileSource &src, uint8_t *out, size_t cap, FilePayload &p);

// ---- The payload in a VoiceRec ----
// The chunks a payload of len bytes needs (1-255).
inline int file_chunks(size_t len) { return len ? (int)((len + kVoiceChunkBytes - 1) / kVoiceChunkBytes) : 1; }
// A VoiceRec built with voice_rec_init(mem, n, max_chunks) has room for max_chunks x 237 bytes laid out
// end to end, starting at file_rec_area (inside its chunks, which are a few bytes more than 237 apart). Build the payload
// there, then file_rec_spread moves each 237-byte piece into its own chunk (the last first, so nothing is
// overwritten before it has moved) and fills in the chunk headers (pred 0, step 0, len). Returns the
// chunks used, or 0 if len doesn't fit. No second buffer: memory is the VoiceRec alone.
uint8_t *file_rec_area(VoiceRec *r);
inline size_t file_rec_area_cap(const VoiceRec *r) { return r ? (size_t)r->max_chunks * kVoiceChunkBytes : 0; }
int file_rec_spread(VoiceRec *r, size_t len);

// ---- The sender ----
constexpr int kFileFirstPerTick = 3;      // first sends a controller tick (50 ms): about 60 a second
constexpr int kFileEndTries = 3;          // END refused by the radio this often: VoiceTx's resends carry on

enum class FileTxPhase : uint8_t { Idle = 0, Sending = 1, Done = 2, Failed = 3 };

class FileTx {
 public:
  // rec: holds the payload (file_rec_spread), with xfer, floor, sender, to, codec mu-law, chunk_samples
  // 237, n_samples (the payload's bytes) and max_chunks (= the chunks used) filled in. The caller keeps
  // the memory and frees it once the job has ended (after forget_rec). Sends the first BEGIN.
  void start(VoiceRec *rec, uint32_t now, VoiceLink &l);
  // Every controller tick, also when idle: a job given up still sends its VOICE_ABORTs.
  void tick(uint32_t now, VoiceLink &l);
  void on_ack(const VoiceMsg &m, uint32_t now) { tx_.on_ack(m, now); }
  void on_abort(const VoiceMsg &m, uint32_t now) { tx_.on_abort(m, now); }
  // Stops the job (VOICE_ABORT, 3 sends) unless it had already ended. The phase becomes Failed, err None.
  void cancel(VoiceAbort why, uint32_t now, VoiceLink &l);
  // Back to Idle after the result was taken; the rec is no longer used (pending ABORT sends carry on).
  void reset();

  FileTxPhase phase() const { return phase_; }
  bool active() const { return phase_ == FileTxPhase::Sending; }
  bool ended() const { return phase_ == FileTxPhase::Done || phase_ == FileTxPhase::Failed; }
  VoiceErr err() const { return err_; }
  uint8_t xfer() const { return xfer_; }
  VoiceRec *rec() const { return rec_; }
  const VoiceTx::Stats &stats() const { return stats_; }
  uint32_t first_refused() const { return refused_; }

 private:
  bool send_data(int idx, VoiceLink &l);
  bool send_end(VoiceLink &l);
  void finish(FileTxPhase p, VoiceErr e);

  VoiceTx tx_;
  VoiceRec *rec_ = nullptr;
  FileTxPhase phase_ = FileTxPhase::Idle;
  VoiceErr err_ = VoiceErr::None;
  uint8_t xfer_ = 0, n_ = 0;
  int end_refused_ = 0;
  uint32_t refused_ = 0;
  VoiceTx::Stats stats_ = {};
};

}  // namespace tc
