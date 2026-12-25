// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>

namespace be201 {
enum class Priority { None, Station, Awdl };

// #695: bridge gaps between input events before dozing. PM yield still
// uses zero timeouts and skip-DTIM while AWDL has the radio.
constexpr uint32_t station_timeout_us(bool be201_card) {
  return be201_card ? 250000u : 50000u;
}

// Discovery TLS bursts must not take the firmware quota from the AP.
constexpr unsigned kBulkBurstFrames = 24u;
constexpr size_t kBulkMinFrameBytes = 1000u;
constexpr size_t kFullBulkFrameBytes = 1350u;
constexpr uint64_t kYieldStartFrames = 24;
constexpr size_t kYieldMinFrameBytes = 300;
constexpr uint64_t kYieldTickUS = 25000;
constexpr uint64_t kInteractiveHoldUS = 3000000;
constexpr uint64_t kInputBurstFrames = 8;
constexpr uint64_t kInputBurstUS = 300000;
constexpr uint64_t kFallbackVisitUS = 150000;
constexpr uint64_t kFallbackRxDrainUS = 25000;
constexpr uint64_t kRxBacklogDrainUS = 300000;
constexpr uint64_t kRxSmallMaxPerTick = 3;

constexpr bool within_us(uint64_t now, uint64_t since, uint64_t limit) {
  return since != 0 && now >= since && now - since < limit;
}

constexpr bool should_defer_rx(unsigned cmd_depth, bool delivering, bool queue_nonempty) {
  return cmd_depth || (!delivering && queue_nonempty);
}

inline bool is_stale_tx_sa(bool rotated, const uint8_t active_sa[6],
                           const uint8_t *frame, size_t len) {
  return rotated && len >= 16u && std::memcmp(frame + 10, active_sa, 6) != 0;
}

constexpr bool route_via_agg(bool be201_tx, bool to_peer, bool agreed, bool agg_ready,
                             bool legacy_bulk, size_t len, bool has_queued,
                             uint64_t last_bulk_us, uint64_t last_agg_us, uint64_t now) {
  if (!to_peer || !agreed || !agg_ready) return false;
  if (be201_tx) return len >= 1200u || within_us(now, last_bulk_us, 200000);
  return legacy_bulk || len >= 1200u || has_queued || within_us(now, last_agg_us, 500000);
}

constexpr bool agg_tx_flow_active(bool be201_tx, bool legacy_bulk, bool /*has_queued*/,
                                  unsigned bulk_wait_count, uint64_t last_bulk_us, uint64_t now) {
  return !be201_tx || legacy_bulk || bulk_wait_count || within_us(now, last_bulk_us, 500000);
}

// The AP flushes buffered downlink packets when the station wakes up.
// Suppress arrivals while paused and during the initial drain window, and cap
// per-tick increments so a single-tick burst of background replies cannot trip
// the interactive detector while sustained 60+ Hz input triggers normally.
struct RxBacklogFilter {
  uint64_t last_raw = 0, rx_small_suppressed = 0, yield_resumed_us = 0;
  bool drop_first_after_resume = false;

  void on_resume(uint64_t now) {
    yield_resumed_us = now;
    drop_first_after_resume = true;
  }

  uint64_t sample(uint64_t now, bool paused, uint64_t raw, uint64_t drain_us = kRxBacklogDrainUS) {
    if (raw < last_raw) {
      rx_small_suppressed = raw;
    } else {
      const uint64_t delta = raw - last_raw;
      if (paused || drop_first_after_resume || within_us(now, yield_resumed_us, drain_us))
        rx_small_suppressed += delta;
      else if (delta > kRxSmallMaxPerTick)
        rx_small_suppressed += delta - kRxSmallMaxPerTick;
    }
    if (!paused) drop_first_after_resume = false;
    last_raw = raw;
    return raw - rx_small_suppressed;
  }
};

// BE201 TX-agg uses firmware dynamic quota sharing during quiet AP visits, so
// host software only mutes AWDL during a visit when interactive Wi-Fi is active
// (or on non-TX-agg fallback paths).
constexpr bool mute_awdl_during_visit(bool be201_tx, bool ap_busy) {
  return !be201_tx || ap_busy;
}

// Full-MTU upload/download segments (>= 1350 B) carry weight 2 so a 12-frame
// initial TCP window claims AWDL priority immediately (~5-15 ms), while smaller
// TLS/discovery bursts still need 24 frames >= 1000 B.
constexpr unsigned bulk_frame_weight(bool be201_tx, size_t len) {
  if (!be201_tx) return len >= 300u ? 1u : 0u;
  return len >= kFullBulkFrameBytes ? 2u : len >= kBulkMinFrameBytes ? 1u : 0u;
}
constexpr unsigned bulk_burst_threshold(bool be201_tx) {
  return be201_tx ? kBulkBurstFrames : 8u;
}
constexpr unsigned yield_start_weight(bool be201_card, bool pm_yield, bool tx, size_t len) {
  if (be201_card) return bulk_frame_weight(true, len);
  return tx && pm_yield ? 4u : 1u;
}
constexpr uint64_t yield_keepalive_weight(bool be201_card, bool pm_yield, bool tx, size_t len) {
  if (be201_card) return len >= kYieldMinFrameBytes ? 1u : 0u;
  return tx && pm_yield ? 4u : 1u;
}
constexpr bool defer_yield_for_interactive(bool be201_tx, bool ap_busy, bool ba_grace) {
  return be201_tx && ap_busy && !ba_grace;
}

constexpr uint64_t kPeerHoldUS = 1800000;
constexpr bool peer_live(uint64_t last, uint64_t now) {
  return within_us(now, last, kPeerHoldUS);
}

template<class Entry, size_t N>
Entry &peer_slot(Entry (&entries)[N], const uint8_t peer[6]) {
  Entry *oldest = entries;
  for (auto &e : entries) {
    if (e.used && !std::memcmp(e.mac, peer, 6)) return e;
    if (!e.used || (oldest->used && e.last_us < oldest->last_us)) oldest = &e;
  }
  *oldest = {};
  oldest->used = true;
  std::memcpy(oldest->mac, peer, 6);
  return *oldest;
}

// The newest 32 positive weights suffice for every burst threshold (at most 24).
struct SlidingWeightWindow {
  static constexpr unsigned kCapacity = 32u;
  uint64_t ts[kCapacity]{};
  uint8_t w[kCapacity]{};
  uint64_t last_ts = 0;
  unsigned head = 0, count = 0, total = 0;

  void reset() { head = count = total = 0; last_ts = 0; }

  void prune(uint64_t now, uint64_t window_us, uint64_t floor_us = 0) {
    if (count && now < last_ts) { reset(); return; }
    while (count) {
      const uint64_t t = ts[head];
      if ((floor_us && t < floor_us) || now - t >= window_us) {
        total -= w[head];
        head = (head + 1u) % kCapacity;
        --count;
      } else {
        break;
      }
    }
  }

  unsigned add(uint64_t now, unsigned weight, uint64_t window_us, uint64_t floor_us = 0) {
    if (!weight) return total;
    prune(now, window_us, floor_us);
    if (floor_us && now < floor_us) return total;
    if (count == kCapacity) {
      total -= w[head];
      head = (head + 1u) % kCapacity;
      --count;
    }
    const unsigned tail = (head + count) % kCapacity;
    ts[tail] = now;
    w[tail] = static_cast<uint8_t>(weight > 255u ? 255u : weight);
    total += w[tail];
    ++count;
    last_ts = now;
    return total;
  }
};

// Publish a peer's entire qualifying burst on the first tick that can pause.
class PeerYieldStarter {
  struct Entry {
    bool used = false;
    uint8_t mac[6]{};
    uint64_t last_us = 0;
    SlidingWeightWindow win[2];  // RX, TX
  } entries[4]{};
  uint64_t floor_us = 0, total_start = 0;

public:
  void reset() { *this = {}; }
  void reset_window(uint64_t now) {
    floor_us = now;
    for (auto &e : entries) {
      e.win[0].reset();
      e.win[1].reset();
    }
  }
  uint64_t note(const uint8_t peer[6], uint64_t now, bool tx, unsigned w,
                uint64_t window_us = 1000000ull, unsigned threshold = kBulkBurstFrames) {
    if (!w) return total_start;
    auto &e = peer_slot(entries, peer);
    auto &win = e.win[tx ? 1u : 0u];
    win.prune(now, window_us, floor_us);
    const unsigned prev = win.total;
    const unsigned cur = win.add(now, w, window_us, floor_us);
    e.last_us = now;
    if (cur >= threshold) total_start += prev < threshold ? cur : w;
    return total_start;
  }
  uint64_t count() const { return total_start; }
};

// Bz retains BA sessions across transfers. Grant warmup once per active RX burst.
class RxBulkTrack {
  struct Entry {
    bool used = false;
    uint8_t mac[6]{};
    uint64_t last_us = 0, live_us = 0, warmup_start_us = 0;
    uint32_t warmup_ba_gen = 0;
    SlidingWeightWindow win;

    void clear_warmup() {
      warmup_start_us = 0;
      warmup_ba_gen = 0;
    }
  } entries[4]{};

public:
  void reset() { *this = {}; }

  void on_rx_ba_closed(const uint8_t peer[6]) {
    for (auto &e : entries)
      if (e.used && !std::memcmp(e.mac, peer, 6)) e.clear_warmup();
  }

  void note(const uint8_t peer[6], uint64_t now, unsigned threshold = kBulkBurstFrames, unsigned weight = 1u) {
    if (!weight) return;
    auto &e = peer_slot(entries, peer);
    if (now < e.last_us) {
      e.live_us = 0;
      e.clear_warmup();
    }
    e.last_us = now;
    if (peer_live(e.live_us, now)) {
      e.live_us = now;
      return;
    }
    if (e.win.add(now, weight, 1000000ull) >= threshold) {
      e.live_us = now;
      e.win.reset();
    }
  }

  template<class HasBa>
  bool any_live_with_ba(uint64_t now, HasBa has_ba) const {
    for (const auto &e : entries)
      if (e.used && peer_live(e.live_us, now) && has_ba(e.mac)) return true;
    return false;
  }
  template<class GetBaGen>
  bool any_ba_grace(uint64_t now, bool paused, GetBaGen ba_gen, uint64_t grace_us) {
    bool grace = false;
    for (auto &e : entries) {
      if (!e.used) continue;
      const bool live = peer_live(e.live_us, now);
      const uint32_t gen = ba_gen(e.mac);
      // A replacement can close and reopen the last TID between two ticks.
      if (!gen || gen != e.warmup_ba_gen || (!live && !paused)) e.clear_warmup();
      if (gen && live && !e.warmup_start_us) {
        e.warmup_start_us = now;
        e.warmup_ba_gen = gen;
      }
      if (within_us(now, e.warmup_start_us, grace_us)) grace = true;
    }
    return grace;
  }
  bool live_for(const uint8_t peer[6], uint64_t now) const {
    return any_live_with_ba(now, [&](const uint8_t *mac) { return !std::memcmp(mac, peer, 6); });
  }
  bool live(uint64_t now) const {
    return any_live_with_ba(now, [](const uint8_t *) { return true; });
  }
};

struct ActivePeerTracker {
  struct BurstEntry {
    bool used = false;
    uint8_t mac[6]{};
    uint64_t last_us = 0;
    SlidingWeightWindow win[2];  // RX or legacy combined, BE201 TX
  } bursts[4]{};
  uint8_t active_peer[6]{};
  uint64_t active_us = 0;

  void reset() { *this = {}; }
  const uint8_t *active(uint64_t now) const {
    return peer_live(active_us, now) ? active_peer : nullptr;
  }
  bool note(const uint8_t peer[6], uint64_t now, bool be201_tx, bool tx, unsigned weight) {
    if (now < active_us) reset();
    if (!weight) return active(now) && !std::memcmp(active_peer, peer, 6);
    // Legacy cards can refresh the previous owner with a single data frame.
    if (active_us && (!be201_tx || active(now)) && !std::memcmp(active_peer, peer, 6)) {
      active_us = now;
      return true;
    }
    auto &b = peer_slot(bursts, peer);
    b.last_us = now;
    const uint64_t window_us = be201_tx ? 1000000ull : 500000ull;
    auto &win = b.win[be201_tx && tx ? 1u : 0u];
    if (win.add(now, weight, window_us) < bulk_burst_threshold(be201_tx) || active(now)) return false;
    std::memcpy(active_peer, peer, 6);
    active_us = now;
    b.win[0].reset();
    b.win[1].reset();
    return true;
  }
};

inline const uint8_t *select_active_xfer_peer(bool be201_tx, bool agg_agreed, const uint8_t agg_peer[6],
                                              bool agg_has_queued, uint64_t agg_tx_ts, uint64_t agg_confirmed_us,
                                              const ActivePeerTracker &tracker, uint64_t now) {
  if (agg_agreed && (be201_tx ? peer_live(agg_confirmed_us, now)
                             : agg_has_queued || peer_live(agg_tx_ts, now)))
    return agg_peer;
  return tracker.active(now);
}

template<class Peers>
bool closed_rx_ba_still_closed(const Peers &peers, const uint8_t peer[6], uint8_t tid) {
  for (const auto &p : peers)
    if (p.used && ((p.valid >> tid) & 1) && !std::memcmp(p.addr, peer, 6)) return false;
  return true;
}

// PM yield leaves MAC 1's link active, so it still competes for airtime.
constexpr Priority low_latency_target(bool txagg, bool associated, bool sta_mac, bool shared,
                                      bool awdl_mac, bool transfer, bool paused, bool visiting_sta = false) {
  if (!txagg || !associated || !sta_mac || shared) return Priority::None;
  if (visiting_sta && !paused) return Priority::Station;
  return awdl_mac && (transfer || paused) ? Priority::Awdl : Priority::Station;
}

struct RxBaSnapshot {
  uint8_t original;
  uint8_t restorable = 0;
  uint16_t ssn[8]{}, window[8]{};

  bool needs_station() const { return restorable != 0; }
  // Include agreements whose host reorder state was already missing.
  uint8_t lost_tids(uint8_t live) const { return static_cast<uint8_t>(original & ~live); }
};

// All open TIDs on a peer share one logical RX BA session.
template<class Peer>
void open_rx_ba_tid(Peer &p, unsigned tid, uint32_t &seq) {
  const bool was_empty = p.valid == 0;
  if (was_empty || !p.rx_ba_gen) {
    if (++seq == 0) ++seq;
    p.rx_ba_gen = seq;
  }
  p.valid |= static_cast<uint8_t>(1u << tid);
}

template<class Peer>
void close_rx_ba_tid(Peer &p, unsigned tid) {
  p.valid &= static_cast<uint8_t>(~(1u << tid));
  if (!p.valid) p.rx_ba_gen = 0;
}

template<class Peer>
void restore_rx_ba_identity(Peer &p, const Peer &saved, unsigned t, uint32_t baid) {
  p.valid |= static_cast<uint8_t>(1u << t);
  p.rx_ba_gen = saved.rx_ba_gen;
  p.baid[t] = baid;
  p.token[t] = saved.token[t];
  p.ssn[t] = saved.ssn[t];
  p.window[t] = saved.window[t];
}

template<class Queue>
unsigned invalidate_deferred_baid(Queue &deferred, uint32_t baid, uint32_t mask, unsigned shift,
                                  uint64_t max_seq = UINT64_MAX) {
  unsigned n = 0;
  for (auto &d : deferred) {
    if (d.seq > max_seq) continue;
    if (d.raw && ((d.reorder_data & mask) >> shift) == baid) {
      d.raw = false;
      ++n;
    }
    if (d.release && !d.cancelled && d.release_baid == baid) {
      d.release = false;
      d.cancelled = true;
      ++n;
    }
  }
  return n;
}

// Reserve space for teardown even when ADDBA fills its entire budget.
template<class AddbaReq>
class BaRxEventQueue {
public:
  static constexpr unsigned kMaxAddba = 16, kMaxDelba = 16, kCapacity = kMaxAddba + kMaxDelba;
  struct Event {
    bool is_delba = false;
    AddbaReq addba{};
    uint8_t delba_peer[6]{};
    uint8_t delba_tid = 0;
  };

  bool push_addba(const AddbaReq &req) {
    if (addba_count == kMaxAddba) return false;
    events[(head + size()) % kCapacity] = Event{false, req};
    ++addba_count;
    return true;
  }
  bool push_delba(const uint8_t peer[6], uint8_t tid) {
    if (delba_count == kMaxDelba) return false;
    auto &ev = events[(head + size()) % kCapacity];
    ev.is_delba = true;
    std::memcpy(ev.delba_peer, peer, 6);
    ev.delba_tid = tid;
    ++delba_count;
    return true;
  }
  bool pop(Event &out) {
    if (empty()) return false;
    out = events[head];
    head = (head + 1) % kCapacity;
    if (out.is_delba) --delba_count;
    else --addba_count;
    return true;
  }
  void clear() { head = addba_count = delba_count = 0; }
  bool empty() const { return size() == 0; }
  unsigned size() const { return addba_count + delba_count; }

private:
  Event events[kCapacity]{};
  unsigned head = 0, addba_count = 0, delba_count = 0;
};

// Device-thread only. One tick can process 16 ADDBAs plus the four
// stations already present. Copy addresses before firmware slots are reused.
class PendingRxDelba {
  struct Notice {
    uint8_t addr[6]{};
    uint8_t tids = 0;
  };

public:
  static constexpr unsigned capacity = 20;

  bool record(const uint8_t peer[6], uint8_t tids) {
    if (!tids) return true;
    for (unsigned i = 0; i < count; ++i) {
      if (!std::memcmp(entries[i].addr, peer, 6)) {
        entries[i].tids |= tids;
        return true;
      }
    }
    if (count == capacity) return false;
    Notice &n = entries[count++];
    std::memcpy(n.addr, peer, 6);
    n.tids = tids;
    return true;
  }

  template<class Peers, class Emit>
  void drain(const Peers &peers, Emit emit) {
    while (count) {
      Notice &n = entries[--count];
      // A later ADDBA in the same batch may have reopened this TID.
      for (const auto &p : peers)
        if (p.used && !std::memcmp(p.addr, n.addr, 6))
          n.tids &= static_cast<uint8_t>(~p.valid);
      for (uint8_t tid = 0; tid < 8; ++tid)
        if ((n.tids >> tid) & 1) emit(n.addr, tid);
    }
  }

private:
  Notice entries[capacity]{};
  unsigned count = 0;
};

// Only the latest RX agreement state for this peer and TID may be retried.
// Keep in-flight slots until their status arrives. Recipient teardown never
// sets ends_ba, which would gate a new TX ADDBA.
template<class Queue>
void cancel_rx_ba(Queue &uq, const uint8_t peer[6], uint8_t tid) {
  for (auto &old : uq) {
    if (old.rx_ba_tid == tid && old.frame.size() >= 10 && !std::memcmp(old.frame.data() + 4, peer, 6)) {
      old.superseded = true;
      if (old.tx.slot < 0) old.tx.abandon = true;
    }
  }
}

template<class Queue>
void queue_rx_ba(Queue &uq, const uint8_t *frame, size_t len, uint8_t tid) {
  cancel_rx_ba(uq, frame + 4, tid);
  typename Queue::value_type next{};
  next.frame.assign(frame, frame + len);
  next.rx_ba_tid = tid;
  uq.push_front(std::move(next));
}

constexpr bool rx_ba_params_match(uint8_t old_token, uint16_t old_ssn, uint16_t old_window,
                                  uint8_t token, uint16_t ssn, uint16_t window) {
  return old_token == token && old_ssn == ssn && old_window == window;
}

constexpr bool eligible(bool fm, bool aggregate, unsigned device, std::string_view firmware,
                        std::string_view version,
                        unsigned mac, unsigned link, unsigned sta, unsigned scd, unsigned tlc) {
  return fm && aggregate && device == 0xa840 &&
         firmware == "iwlwifi-bz-b0-fm-c0-c107.ucode" && version.starts_with("107.") &&
         mac == 4 && link == 8 && sta == 3 && scd == 3 && tlc == 6;
}

constexpr bool valid_progress(unsigned tid, unsigned freed, unsigned queued) {
  return tid == 0 && freed && freed <= queued;
}

// A queue stays owned by firmware until both required operations complete.
// A failed REMOVE may already have run. Do not retry it on the same boot.
template<class Flush, class Remove>
bool release_queue(unsigned queued, Flush flush, Remove remove) {
  return (!queued || flush()) && remove();
}

struct CompletionWatch {
  uint64_t last_us = 0, completed = 0;
  bool pending = false;
  bool expired(uint64_t now, uint64_t frames, unsigned queued) {
    if (!pending || !queued || frames < queued || frames - queued != completed || now < last_us) {
      last_us = now;
      completed = frames >= queued ? frames - queued : 0;
    }
    pending = queued != 0;
    return pending && now - last_us >= 5000000;
  }
};

// UnicastRetry only starts its timers after a successful ring submission.
// A DELBA still waiting for its first slot must not block ADDBA indefinitely.
constexpr bool unsent_delba_expired(uint64_t now, uint64_t queued_us, unsigned attempts) {
  return !attempts && now >= queued_us && now - queued_us >= 1000000;
}

constexpr unsigned filter_port(bool concurrent) { return concurrent ? 1u : 0u; }

// Only a sustained payload burst can claim the single listener TX queue.
// Keep this history independent of RX station lifetime and background ACKs.
struct TxDemand {
  struct Peer {
    uint8_t mac[6]{};
    uint64_t start = 0, last = 0, retry = 0;
    unsigned frames = 0;
    unsigned failures = 0; /* consecutive no-BA stalls for this MAC */
  } peers[8]{};

  static constexpr uint64_t cooldown_us(unsigned failures) {
    return failures >= 3 ? 30000000ull : failures == 2 ? 10000000ull : 2500000ull;
  }

  Peer *existing(const uint8_t *mac) {
    for (auto &p : peers)
      if (!std::memcmp(mac, p.mac, 6)) return &p;
    return nullptr;
  }

  Peer &find(const uint8_t *mac) {
    Peer *oldest = peers;
    for (auto &p : peers) {
      if (!std::memcmp(mac, p.mac, 6)) return p;
      if (p.last < oldest->last) oldest = &p;
    }
    *oldest = {};
    std::memcpy(oldest->mac, mac, 6);
    return *oldest;
  }

  bool note(const uint8_t *mac, size_t len, uint64_t now) {
    if (len < 1200) return false;
    auto &p = find(mac);
    if (now < p.last) {
      p.frames = 0;
      p.retry = 0;
    }
    p.last = now;
    if (now < p.retry) return false;
    if (!p.frames || now - p.start > 100000) {
      p.frames = 0;
      p.start = now;
    }
    if (p.frames < 24) ++p.frames;
    return p.frames >= 24;
  }

  void failed(const uint8_t *mac, uint64_t now) {
    auto &p = find(mac);
    p.frames = 0;
    p.last = now;
    if (p.failures < 3) ++p.failures;
    const auto delay = cooldown_us(p.failures);
    p.retry = now > UINT64_MAX - delay ? UINT64_MAX : now + delay;
  }

  // A peer that stayed silent during an HE80 attempt is retried at VHT80
  // immediately. This is not a failed aggregation backoff: the VHT80 retry
  // must be the first attempt counted against this MAC's failure sequence.
  void retry_now(const uint8_t *mac, uint64_t now) {
    auto &p = find(mac);
    p.failures = 0;
    p.frames = 24;
    p.start = p.last = p.retry = now;
  }

  void acked(const uint8_t *mac) {
    if (Peer *p = existing(mac)) {
      p->failures = 0;
      p->retry = 0;
    }
  }
};

// Per-MAC TX-TLC capability cache. New peers try HE80 (mode 3, MCS 4..11).
// A peer that completes no Block Ack under HE80 is remembered as VHT80-only
// (mode 2, MCS 4..9) until eviction or device reset. A real Block Ack under HE80
// locks the peer to HE80 so a later transient stall cannot downgrade it.
struct TlcCache {
  static constexpr unsigned kEntries = 16;
  struct Entry {
    uint8_t mac[6]{};
    uint64_t last_us = 0;
    bool used = false;
    bool vht_only = false;
    bool he_ok = false;
  } entries[kEntries]{};

  const Entry *find(const uint8_t *mac) const {
    for (const auto &e : entries)
      if (e.used && !std::memcmp(e.mac, mac, 6)) return &e;
    return nullptr;
  }

  Entry &touch(const uint8_t *mac, uint64_t now) {
    Entry *free_slot = nullptr;
    Entry *oldest = &entries[0];
    for (auto &e : entries) {
      if (e.used && !std::memcmp(e.mac, mac, 6)) {
        e.last_us = now;
        return e;
      }
      if (!e.used && !free_slot) free_slot = &e;
      if (e.used && e.last_us < oldest->last_us) oldest = &e;
    }
    Entry &e = free_slot ? *free_slot : *oldest;
    e = {};
    std::memcpy(e.mac, mac, 6);
    e.used = true;
    e.last_us = now;
    return e;
  }

  bool prefer_he(const uint8_t *mac, uint64_t now) { return !touch(mac, now).vht_only; }

  void note_ba(const uint8_t *mac, uint64_t now, bool used_he) {
    if (!used_he) return;
    Entry &e = touch(mac, now);
    e.he_ok = true;
    e.vht_only = false;
  }

  // Returns true when this no-BA stall is an HE80 incompatibility that must
  // be retried immediately at VHT80.
  bool note_no_ba(const uint8_t *mac, uint64_t now, bool used_he, uint64_t ba_acked) {
    if (!used_he) return false;
    Entry &e = touch(mac, now);
    if (ba_acked) {
      e.he_ok = true;
      e.vht_only = false;
      return false;
    }
    if (e.he_ok || e.vht_only) return false;
    e.vht_only = true;
    return true;
  }

  bool vht_only(const uint8_t *mac) const {
    const Entry *e = find(mac);
    return e && e->vht_only;
  }

  bool he_ok(const uint8_t *mac) const {
    const Entry *e = find(mac);
    return e && e->he_ok;
  }

  // FLUSH and REMOVE poll RX too. Read the live counter again after both
  // commands before committing a downgrade, even on a timed-out drain.
  template<class Retire>
  bool finish_stall(const uint8_t *mac, uint64_t now, bool he, const uint64_t &acked, Retire retire,
                    uint64_t kept_acked = 0) {
    // Every stalled station needs STA_REMOVE, regardless of its rate mode.
    // A kept session already proved its mode before this burst.
    if (acked == kept_acked && !retire()) return false;
    if (kept_acked) return false;
    return note_no_ba(mac, now, he, acked);
  }
};

// Let a stopped queue drain naturally. If responses are lost, the next
// setup must flush and remove that queue before reusing its DMA ring.
inline bool can_setup(uint64_t stopped_us, uint64_t now, unsigned queued) {
  return !queued || (stopped_us && now >= stopped_us && now - stopped_us >= 1000000);
}

inline bool can_switch(uint64_t idle_us, unsigned queued, size_t waiting) {
  return idle_us >= 500000 && !queued && !waiting;
}

// Reset the aggregation counters for a new TX session only after the previous
// session's queue has completely drained.
template<class Stats>
inline bool begin_session(Stats &stats, unsigned queued) {
  if (queued) return false;
  stats = {};
  return true;
}

// HE80 peers are judged after 64 completed frames; VHT80 peers keep
// the original 128-frame threshold. A real Block Ack (acked > 0) is never a
// stall.
inline bool stalled(bool he, uint64_t completed, uint64_t acked) {
  return !acked && completed >= (he ? 64u : 128u);
}

template<class Peers>
int eviction_slot(const Peers &peers, bool pinned, int queue_owner) {
  int oldest = -1;
  int i = 0;
  for (const auto &p : peers) {
    if (p.used && !(pinned && i == 0) && i != queue_owner &&
        (oldest < 0 || p.last_us < peers[oldest].last_us)) oldest = i;
    ++i;
  }
  return oldest;
}

constexpr unsigned kProbeAsks = 4;

// Allow the final request a full response interval. A refusal is never silence.
inline bool probe_direct(unsigned asks, bool interval_elapsed, bool answered, bool refused) {
  return asks >= kProbeAsks && interval_elapsed && !answered && !refused;
}

// Peer slots still holding a firmware TLC slot other than `keep_slot`. A
// firmware TLC slot is only returned by STA_REMOVE, not SCD_QUEUE_CONFIG REMOVE.
template<class Peers>
unsigned tlc_slots_to_retire(const Peers &peers, int keep_slot, unsigned *out, unsigned max) {
  unsigned n = 0;
  const unsigned count = static_cast<unsigned>(sizeof(peers) / sizeof(peers[0]));
  for (unsigned i = 0; i < count; i++) {
    if (static_cast<int>(i) == keep_slot || !peers[i].used || !peers[i].tlc_active) continue;
    if (out && n < max) out[n] = i;
    ++n;
  }
  return n;
}

// An HE80 -> VHT80 downgrade keeps the same peer address, but the firmware
// still holds its stalled HE TLC context in both UMAC and LMAC until
// STA_REMOVE. Return the active peer slot to retire before rebuilding that
// peer at VHT80, or -1 when no downgrade or peer slot is active.
template<class Peers>
int downgrade_retire_slot(const Peers &peers, int active_slot, bool downgraded) {
  if (!downgraded || active_slot < 0) return -1;
  const unsigned slot = static_cast<unsigned>(active_slot);
  const unsigned count = static_cast<unsigned>(sizeof(peers) / sizeof(peers[0]));
  if (slot >= count || !peers[slot].used) return -1;
  return active_slot;
}

// Refresh only an existing RX peer's activity stamp; never creates a station.
template<class Peers>
bool note_rx_peer(Peers &peers, const uint8_t *mac, uint64_t now) {
  for (auto &p : peers) {
    if (p.used && !std::memcmp(p.addr, mac, 6)) {
      p.last_us = now;
      return true;
    }
  }
  return false;
}

// RX A-MSDU can only be advertised when the 8 KiB DMA receive buffers exist.
inline bool rx_amsdu_supported(bool he80, size_t rx_buf_bytes) {
  return he80 && rx_buf_bytes >= 8192;
}
} // namespace be201
