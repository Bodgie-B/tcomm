#include "protocol.h"
#include "status.h"
#include <string.h>

namespace tc {

namespace {

struct Writer {
  uint8_t *p;
  size_t cap, n = 0;
  bool ok = true;
  Writer(uint8_t *out, size_t c) : p(out), cap(c) {}
  void u8(uint8_t v) {
    if (n + 1 > cap) { ok = false; return; }
    p[n++] = v;
  }
  void u16(uint16_t v) { u8(v & 0xFF); u8(v >> 8); }
  void u32(uint32_t v) { u16(v & 0xFFFF); u16(v >> 16); }
  void bytes(const void *src, size_t len) {
    if (n + len > cap) { ok = false; return; }
    memcpy(p + n, src, len);
    n += len;
  }
};

struct Reader {
  const uint8_t *p;
  size_t len, n = 0;
  bool ok = true;
  Reader(const uint8_t *in, size_t l) : p(in), len(l) {}
  uint8_t u8() {
    if (n + 1 > len) { ok = false; return 0; }
    return p[n++];
  }
  uint16_t u16() { uint16_t lo = u8(); return (uint16_t)(lo | (u8() << 8)); }
  uint32_t u32() { uint32_t lo = u16(); return lo | ((uint32_t)u16() << 16); }
  bool done() const { return ok && n == len; }
};

bool latest_wins(MsgType t) {
  return t == MsgType::State || t == MsgType::DogMsg || t == MsgType::Reading || t == MsgType::Outside ||
         t == MsgType::EventSum || t == MsgType::Mail || t == MsgType::Requests || t == MsgType::Note || t == MsgType::Notice ||
         t == MsgType::Rooms;
}

}  // namespace

size_t encode(const Msg &m, uint8_t *out, size_t cap) {
  Writer w(out, cap);
  w.u8(kProtoVersion);
  w.u8((uint8_t)m.type);
  w.u8(m.sender);
  w.u16(m.seq);
  switch (m.type) {
    case MsgType::State:
      w.u8(m.u.state.status); w.u8(m.u.state.flags); w.u32(m.u.state.since); w.u32(m.u.state.until);
      w.u8(m.u.state.fallback); w.u32(m.u.state.clock); w.u8(m.u.state.clock_quality);
      if (m.u.state.has_sub) {  // only to a panel that said it reads it (kStateSubstatus)
        if (!sub_valid((Status)m.u.state.status, m.u.state.sub)) return 0;
        w.u8(m.u.state.sub);
      }
      break;
    case MsgType::Knock: w.u16(m.u.knock.id); break;
    case MsgType::Reply:
      if (m.u.reply.dismissed && (m.u.reply.come_on || m.u.reply.phone)) return 0;  // a dismiss is no answer
      w.u16(m.u.reply.id);
      w.u8((uint8_t)(m.u.reply.dismissed ? 4 : (m.u.reply.come_on ? 1 : 0) | (m.u.reply.phone ? 2 : 0)));
      break;
    case MsgType::Ack: w.u16(m.u.ack.seq); w.u8(m.u.ack.type); break;
    case MsgType::DogMsg:
      for (int i = 0; i < 2; i++) { w.u8(m.u.dog.out[i]); w.u32(m.u.dog.since[i]); w.u32(m.u.dog.ver[i]); }
      break;
    case MsgType::Reading:
      w.u8(m.u.reading.flags); w.u16((uint16_t)m.u.reading.temp_tenths_f); w.u16(m.u.reading.humidity_tenths);
      break;
    case MsgType::Lucy: w.u8(m.u.lucy.out ? 1 : 0); w.u32(m.u.lucy.since); break;
    case MsgType::Outside: {
      size_t len = strnlen(m.u.outside.phrase, kMaxPhrase);
      w.u8(m.u.outside.flags); w.u16((uint16_t)m.u.outside.temp_tenths_f); w.u8(m.u.outside.humidity);
      w.u8(m.u.outside.forecast); w.u32(m.u.outside.time); w.u8((uint8_t)len); w.bytes(m.u.outside.phrase, len);
      break;
    }
    case MsgType::EventMsg:
      if (m.u.event.len == 0 || m.u.event.len > kEventWireMax) return 0;
      w.bytes(m.u.event.data, m.u.event.len);
      break;
    case MsgType::EventSum: w.u16(m.u.sum.count); w.u32(m.u.sum.digest); w.u8(m.u.sum.flags); break;
    case MsgType::Mail: w.u8(m.u.mail.waiting == 2 ? 2 : m.u.mail.waiting ? 1 : 0); w.u32(m.u.mail.since); w.u32(m.u.mail.ver); break;
    case MsgType::Comfort: {
      const ComfortAnswer &c = m.u.comfort;
      w.u32(c.n); w.u32(c.utc); w.u32((uint32_t)c.offset);
      w.u8(c.clock_q); w.u8(c.feel); w.u8(c.ask); w.u8(c.sent); w.u8(c.status); w.u8(c.have);
      w.u16((uint16_t)c.in_t); w.u16(c.in_h); w.u16((uint16_t)c.up_t); w.u16(c.up_h); w.u16((uint16_t)c.out_t);
      w.u8(c.out_h); w.u32(c.removed);
      break;
    }
    case MsgType::ComfortDel:
      w.u32(m.u.comfort_del.n); w.u32(m.u.comfort_del.removed); w.u32((uint32_t)m.u.comfort_del.offset);
      break;
    case MsgType::Update: w.u8(0); break;  // one reserved byte
    case MsgType::MailAck: w.u8(0); break;  // one reserved byte
    case MsgType::PhoneAnswer:
      if (m.u.phone.floor > 1 || m.u.phone.id == 0) return 0;
      w.u8(m.u.phone.floor); w.u16(m.u.phone.id); w.u8(m.u.phone.come_on ? 1 : 0);
      break;
    case MsgType::Notice: {
      const auto &n = m.u.notice;
      if (n.kind < 1 || n.kind > kNoticeKinds || n.floor > 1) return 0;
      size_t len = strnlen(n.text, kNoticeTextMax);
      w.u8(n.kind); w.u8(n.floor); w.u16((uint16_t)n.value); w.u32(n.time); w.u8((uint8_t)len); w.bytes(n.text, len);
      break;
    }
    case MsgType::Rooms: {
      const auto &r = m.u.rooms;
      if ((r.flags & ~kRoomsFlagsAll) || ((r.flags & kRoomsOccupied) && !(r.flags & kRoomsOccKnown)) || r.up_h > 1000 ||
          r.down_h > 1000)
        return 0;
      w.u8(r.flags); w.u16((uint16_t)r.up_t); w.u16(r.up_h); w.u16((uint16_t)r.down_t); w.u16(r.down_h); w.u32(r.time);
      break;
    }
    case MsgType::Note: {
      const NoteState &n = m.u.note.st;
      if (m.u.note.floor > 1) return 0;
      size_t len = strnlen(n.text, kNoteTextMax);
      w.u8(m.u.note.floor); w.u8((uint8_t)len); w.bytes(n.text, len);
      w.u32(n.set); w.u32(n.until); w.u32(n.since); w.u32(n.ver);
      break;
    }
    case MsgType::Requests: {
      const RequestState &r = m.u.req;
      if (r.n > kMaxArrows) return 0;
      w.u8(r.n);
      for (int i = 0; i < kMaxArrows; i++) {
        bool used = i < r.n;
        w.u8(used ? r.a[i].ask : 0); w.u8(used ? r.a[i].source : 0); w.u32(used ? r.a[i].sent : 0);
      }
      w.u32(r.acted); w.u8(r.acted_dismissed ? 1 : 0); w.u32(r.since); w.u32(r.ver);
      break;
    }
    default: return 0;
  }
  return w.ok ? w.n : 0;
}

bool decode(const uint8_t *in, size_t len, Msg &m) {
  if (!in || len < 5 || len > kMaxMsg) return false;
  Reader r(in, len);
  if (r.u8() != kProtoVersion) return false;
  uint8_t type = r.u8();
  m = Msg();
  m.sender = r.u8();
  m.seq = r.u16();
  if (m.sender > kSenderGateway) return false;
  switch ((MsgType)type) {
    case MsgType::State: {
      auto &s = m.u.state;
      s.status = r.u8(); s.flags = r.u8(); s.since = r.u32(); s.until = r.u32();
      s.fallback = r.u8(); s.clock = r.u32(); s.clock_quality = r.u8();
      if (!status_valid(s.status) || !status_valid(s.fallback) || s.clock_quality > kClockNetwork) return false;
      // Mike, 2026-11-26: the substatus byte, from a panel that knows we read it; the 21-byte STATE of
      // older firmware means the status's default. A value that isn't one of the status's options is
      // malformed.
      if (r.ok && r.n < len) {
        s.sub = r.u8();
        s.has_sub = 1;
        if (!sub_valid((Status)s.status, s.sub)) return false;
      } else {
        s.sub = (uint8_t)default_sub((Status)s.status);
      }
      break;
    }
    case MsgType::Knock: m.u.knock.id = r.u16(); if (m.u.knock.id == 0) return false; break;
    case MsgType::Reply:
    {
      m.u.reply.id = r.u16();
      uint8_t a = r.u8();
      if ((a > 3 && a != 4) || m.u.reply.id == 0) return false;  // 4 alone: dismissed (2026-11-15)
      m.u.reply.come_on = a & 1; m.u.reply.phone = (a >> 1) & 1; m.u.reply.dismissed = (a >> 2) & 1;
      break;
    }
    case MsgType::Ack: m.u.ack.seq = r.u16(); m.u.ack.type = r.u8(); break;
    case MsgType::DogMsg:
      for (int i = 0; i < 2; i++) {
        m.u.dog.out[i] = r.u8(); m.u.dog.since[i] = r.u32(); m.u.dog.ver[i] = r.u32();
        if (m.u.dog.out[i] > 1) return false;
      }
      break;
    case MsgType::Reading:
      m.u.reading.flags = r.u8(); m.u.reading.temp_tenths_f = (int16_t)r.u16(); m.u.reading.humidity_tenths = r.u16();
      if (m.u.reading.humidity_tenths > 1000) return false;
      break;
    case MsgType::Lucy: m.u.lucy.out = r.u8(); m.u.lucy.since = r.u32(); if (m.u.lucy.out > 1) return false; break;
    case MsgType::Outside: {
      auto &o = m.u.outside;
      o.flags = r.u8(); o.temp_tenths_f = (int16_t)r.u16(); o.humidity = r.u8(); o.forecast = r.u8();
      o.time = r.u32(); o.phrase_len = r.u8();
      if (o.phrase_len > kMaxPhrase || o.humidity > 100) return false;  // an unknown forecast still has a reading
      for (uint8_t i = 0; i < o.phrase_len; i++) {
        char c = (char)r.u8();
        if ((uint8_t)c < 0x20 || (uint8_t)c > 0x7E) c = '?';  // fonts carry ASCII only
        o.phrase[i] = c;
      }
      o.phrase[o.phrase_len] = 0;
      break;
    }
    case MsgType::EventMsg: {
      size_t n = len - r.n;
      Event e;
      if (n == 0 || n > kEventWireMax || event_read(in + r.n, n, e) != n) return false;
      m.u.event.len = (uint8_t)n;
      memcpy(m.u.event.data, in + r.n, n);
      r.n = len;
      break;
    }
    case MsgType::EventSum:
      m.u.sum.count = r.u16(); m.u.sum.digest = r.u32(); m.u.sum.flags = r.u8();
      if (m.u.sum.count > kMaxEvents) return false;
      break;
    case MsgType::Mail:
      m.u.mail.waiting = r.u8(); m.u.mail.since = r.u32(); m.u.mail.ver = r.u32();
      if (m.u.mail.waiting > 2) return false;  // 2 = no mail (Mike, 2026-11-18)
      break;
    case MsgType::Comfort: {
      ComfortAnswer &c = m.u.comfort;
      c.n = r.u32(); c.utc = r.u32(); c.offset = (int32_t)r.u32();
      c.clock_q = r.u8(); c.feel = r.u8(); c.ask = r.u8(); c.sent = r.u8(); c.status = r.u8(); c.have = r.u8();
      c.in_t = (int16_t)r.u16(); c.in_h = r.u16(); c.up_t = (int16_t)r.u16(); c.up_h = r.u16(); c.out_t = (int16_t)r.u16();
      c.out_h = r.u8(); c.removed = r.u32();
      if (!feel_valid(c.feel) || !ask_valid(c.ask) || !ask_sent_valid(c.sent) || !status_valid(c.status)) return false;
      break;
    }
    case MsgType::ComfortDel:
      m.u.comfort_del.n = r.u32(); m.u.comfort_del.removed = r.u32(); m.u.comfort_del.offset = (int32_t)r.u32();
      if (m.u.comfort_del.n == 0) return false;
      break;
    case MsgType::Note: {
      uint8_t floor = r.u8();
      uint8_t tlen = r.u8();
      if (floor > 1 || tlen > kNoteTextMax) return false;
      NoteState &n = m.u.note.st;
      for (int i = 0; i < tlen; i++) {
        char c = (char)r.u8();
        if (c == 0) return false;  // no NUL inside the text
        n.text[i] = c;
      }
      n.text[tlen] = 0;
      m.u.note.floor = floor;
      n.set = r.u32(); n.until = r.u32(); n.since = r.u32(); n.ver = r.u32();
      break;
    }
    case MsgType::Notice: {
      auto &n = m.u.notice;
      n.kind = r.u8(); n.floor = r.u8(); n.value = (int16_t)r.u16(); n.time = r.u32(); n.text_len = r.u8();
      if (n.kind < 1 || n.kind > kNoticeKinds || n.floor > 1 || n.text_len > kNoticeTextMax) return false;
      for (uint8_t i = 0; i < n.text_len; i++) {
        char c = (char)r.u8();
        if ((uint8_t)c < 0x20 || (uint8_t)c > 0x7E) c = '?';  // printable ASCII only, like OUTSIDE's phrase
        n.text[i] = c;
      }
      n.text[n.text_len] = 0;
      break;
    }
    case MsgType::Rooms: {
      auto &o = m.u.rooms;
      o.flags = r.u8(); o.up_t = (int16_t)r.u16(); o.up_h = r.u16(); o.down_t = (int16_t)r.u16(); o.down_h = r.u16();
      o.time = r.u32();
      if ((o.flags & ~kRoomsFlagsAll) || ((o.flags & kRoomsOccupied) && !(o.flags & kRoomsOccKnown)) || o.up_h > 1000 ||
          o.down_h > 1000)
        return false;
      break;
    }
    case MsgType::Update:
    case MsgType::MailAck:
      r.u8();  // the reserved byte: any value is accepted, so a later use can't break this version
      break;
    case MsgType::PhoneAnswer:
      m.u.phone.floor = r.u8(); m.u.phone.id = r.u16(); m.u.phone.come_on = r.u8();
      if (m.u.phone.floor > 1 || m.u.phone.id == 0 || m.u.phone.come_on > 1) return false;
      break;
    case MsgType::Requests: {
      RequestState &q = m.u.req;
      q.n = r.u8();
      for (int i = 0; i < kMaxArrows; i++) {
        q.a[i].ask = r.u8(); q.a[i].source = r.u8(); q.a[i].sent = r.u32();
      }
      q.acted = r.u32();
      uint8_t dismissed = r.u8();  // a bool would turn a bad byte into true
      q.acted_dismissed = dismissed != 0;
      q.since = r.u32(); q.ver = r.u32();
      if (q.n > kMaxArrows || dismissed > 1) return false;
      for (int i = 0; i < kMaxArrows; i++) {
        if (i >= q.n) { q.a[i] = ReqArrow{0, 0, 0}; continue; }
        if (!ask_valid(q.a[i].ask) || q.a[i].ask == (uint8_t)Ask::None || !req_source_valid(q.a[i].source)) return false;
      }
      break;
    }
    default: return false;
  }
  m.type = (MsgType)type;
  return r.done();
}

bool Dedup::seen(uint8_t sender, uint16_t seq, uint32_t mono_ms) {
  for (auto &e : e_) {
    int32_t age = ms_diff(mono_ms, e.at);
    if (e.used && (age >= (int32_t)kKeepMs || age < 0)) e.used = false;  // < 0: stored ~25 days ago, wrapped
    if (e.used && e.sender == sender && e.seq == seq) return true;
  }
  // Prefer a free slot; otherwise overwrite round-robin (the oldest, given steady traffic).
  for (auto &e : e_) {
    if (!e.used) { e = Entry{sender, seq, mono_ms, true}; return false; }
  }
  e_[next_] = Entry{sender, seq, mono_ms, true};
  next_ = (uint8_t)((next_ + 1) % (sizeof(e_) / sizeof(e_[0])));
  return false;
}

uint16_t RetryQueue::push(Msg m, uint8_t sender, uint32_t mono_ms) {
  Slot *slot = nullptr;
  // A NOTE is latest-wins per floor (Mike, 2026-11-07), so the floor is part of the match.
  // A NOTICE replaces an unsent one of the same kind and floor, and at most kNoticeQueueMax wait at
  // once (Mike, 2026-11-11): a newer one beyond that is dropped, never queued behind panel traffic.
  const uint8_t key = m.type == MsgType::Note ? m.u.note.floor
                      : m.type == MsgType::Notice ? (uint8_t)((m.u.notice.kind << 1) | (m.u.notice.floor & 1) | (!memcmp(m.u.notice.text, "PATIO", 5) ? 0x80 : !memcmp(m.u.notice.text, "CARPO", 5) ? 0x40 : 0)) : 0;
  // The patio's and the carport's light taps (2026-12-28) have keys of their own: one never replaces another.
  if (latest_wins(m.type)) {
    for (auto &s : s_) if (s.used && s.f.type == m.type && s.key == key) { slot = &s; break; }
  }
  // Two more for the status kind, which is the light buttons: all three lights can be tapped at once.
  if (!slot && m.type == MsgType::Notice &&
      pending(MsgType::Notice) >= kNoticeQueueMax + (m.u.notice.kind == (uint8_t)NoticeKind::Status ? 2 : 0)) return 0;
  if (!slot) for (auto &s : s_) if (!s.used) { slot = &s; break; }
  if (!slot) return 0;
  m.sender = sender;
  m.seq = seq_;
  seq_ = (uint16_t)(seq_ + 1);
  if (seq_ == 0) seq_ = 1;
  size_t n = encode(m, slot->f.data, sizeof(slot->f.data));
  if (!n) { slot->used = false; return 0; }
  slot->used = true;
  slot->f.len = n;
  slot->f.seq = m.seq;
  slot->f.type = m.type;
  slot->tries = 0;
  slot->key = key;
  slot->first = mono_ms;
  slot->knock_id = m.type == MsgType::Knock ? m.u.knock.id : m.type == MsgType::Reply ? m.u.reply.id : 0;
  return m.seq;
}

uint32_t RetryQueue::next_at(const Slot &s) {
  if (s.tries == 0) return s.first;
  return s.last + (kOffsetsMs[s.tries] - kOffsetsMs[s.tries - 1]);
}

const RetryQueue::Frame *RetryQueue::due(uint32_t mono_ms) {
  // Three passes: panel traffic first, a NOTICE only when none of that is due, and a ROOMS (Mike,
  // 2026-11-22) only when no NOTICE is due either.
  for (int pass = 0; pass < 3; pass++) {
    const Slot *best = nullptr;
    for (const auto &s : s_) {
      const int lane = s.f.type == MsgType::Rooms ? 2 : s.f.type == MsgType::Notice ? 1 : 0;
      if (!s.used || s.tries >= kTries || lane != pass) continue;
      uint32_t at = next_at(s);
      if (!ms_reached(mono_ms, at)) continue;
      if (!best || ms_diff(at, next_at(*best)) < 0) best = &s;
    }
    if (best) return &best->f;
  }
  return nullptr;
}

void RetryQueue::sent(uint16_t seq, uint32_t mono_ms) {
  for (auto &s : s_) {
    if (s.used && s.f.seq == seq) {
      s.tries++;
      s.last = mono_ms;
      return;
    }
  }
}

bool RetryQueue::ack(uint16_t seq, Result &r) {
  for (auto &s : s_) {
    if (s.used && s.f.seq == seq) {
      r = Result{false, seq, s.f.type, s.knock_id};
      s.used = false;
      return true;
    }
  }
  return false;
}

bool RetryQueue::expired(uint32_t mono_ms, Result &r) {
  for (auto &s : s_) {
    if (s.used && s.tries >= kTries &&
        ms_diff(mono_ms, s.last) >= (int32_t)(kGiveUpMs - kOffsetsMs[kTries - 1])) {
      r = Result{true, s.f.seq, s.f.type, s.knock_id};
      s.used = false;
      return true;
    }
  }
  return false;
}

int RetryQueue::pending() const {
  int n = 0;
  for (const auto &s : s_) n += s.used && !for_gateway(s.f.type);
  return n;
}

int RetryQueue::pending(MsgType t) const {
  int n = 0;
  for (const auto &s : s_) n += s.used && s.f.type == t;
  return n;
}

const char *msg_name(MsgType t) {
  switch (t) {
    case MsgType::State: return "STATE";
    case MsgType::Knock: return "KNOCK";
    case MsgType::Reply: return "REPLY";
    case MsgType::Ack: return "ACK";
    case MsgType::DogMsg: return "DOG";
    case MsgType::Reading: return "READING";
    case MsgType::Lucy: return "LUCY";
    case MsgType::Outside: return "OUTSIDE";
    case MsgType::EventMsg: return "EVENT";
    case MsgType::EventSum: return "EVENT_SUM";
    case MsgType::Mail: return "MAIL";
    case MsgType::Comfort: return "COMFORT";
    case MsgType::Requests: return "REQUESTS";
    case MsgType::ComfortDel: return "COMFORT_DEL";
    case MsgType::Update: return "UPDATE";
    case MsgType::Note: return "NOTE";
    case MsgType::Notice: return "NOTICE";
    case MsgType::PhoneAnswer: return "PHONE_ANSWER";
    case MsgType::MailAck: return "MAIL_ACK";
    case MsgType::Rooms: return "ROOMS";
  }
  return "?";
}

}  // namespace tc
