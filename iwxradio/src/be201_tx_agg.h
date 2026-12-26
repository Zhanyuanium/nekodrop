// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "awdl_policy.h"
#include "iwx_frame.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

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
constexpr uint64_t kInputBurstUS = 200000;
constexpr uint64_t kFallbackVisitUS = 200000;
constexpr uint64_t kFallbackRxDrainUS = 25000;
constexpr uint64_t kRxBacklogDrainUS = 220000;

constexpr uint64_t kSmallRatePerTick = 2;
constexpr uint64_t kSmallBucketMax = 4;
static_assert(kSmallBucketMax < kInputBurstFrames);

constexpr uint64_t small_frames_tick_cap(uint64_t dt_us, uint64_t base = kSmallRatePerTick) {
  if (dt_us <= kYieldTickUS || !base) return base;
  if (dt_us >= kSmallBucketMax * kYieldTickUS || base >= kSmallBucketMax)
    return kSmallBucketMax;
  return (std::min)(kSmallBucketMax, (dt_us * base + kYieldTickUS - 1) / kYieldTickUS);
}
constexpr uint64_t kTxBurstHoldUS = 500000;
constexpr uint64_t kSwitchRequestHoldUS = 1500000;
constexpr unsigned kTxReenterFrames = 8;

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

struct TxActivity {
  // burst_us follows the requested destination. peer_burst_us belongs to
  // the current agreement even if another peer wins the rest of the batch.
  uint64_t burst_us = 0, last_peer_us = 0, peer_burst_us = 0;

  bool requested(uint64_t now, bool retry_vht, bool switch_pending) const {
    return retry_vht || switch_pending || within_us(now, burst_us, kTxBurstHoldUS);
  }

  bool switch_requested(uint64_t now, bool retry_vht) const {
    return retry_vht || within_us(now, burst_us, kSwitchRequestHoldUS);
  }

  bool bulk_active(uint64_t now, bool off, bool dest_active, bool retry_current) const {
    if (off) return dest_active;
    return retry_current || within_us(now, peer_burst_us, kTxBurstHoldUS);
  }

  void note(uint64_t now, bool demand_hit, bool to_peer, bool asking, size_t len) {
    if (!to_peer) {
      if (demand_hit) burst_us = now;
      return;
    }
    if (demand_hit) peer_burst_us = now;
    if (demand_hit || (asking && len >= 1200)) last_peer_us = now;
  }

  bool submitted(uint64_t now, unsigned &bulk_wait_count, bool be201_tx) {
    const bool refresh = !be201_tx || bulk_wait_count >= kTxReenterFrames;
    if (refresh) peer_burst_us = last_peer_us = now;
    if (bulk_wait_count) --bulk_wait_count;
    return refresh;
  }
};

template<class Agg>
void record_demand(Agg &agg, const uint8_t *mac, uint64_t now, bool hit, bool to_peer, bool asking, size_t len) {
  agg.activity.note(now, hit, to_peer, asking, len);
  // A renewed burst on the current agreement must preserve another peer's request.
  if (!hit || to_peer) return;
  if (std::memcmp(agg.dest, mac, 6)) agg.switch_pending = false;
  std::memcpy(agg.dest, mac, 6);
  agg.have_dest = true;
}

constexpr bool agg_tx_flow_active(unsigned bulk_wait_count, uint64_t peer_burst_us, uint64_t now) {
  return bulk_wait_count || within_us(now, peer_burst_us, kTxBurstHoldUS);
}

// A retained agreement can outlive a transfer. Only sustained demand can
// restart it, but queued frames must stay ordered across peer away windows.
constexpr bool route_via_agg(bool be201_tx, bool to_peer, bool agreed, bool agg_ready,
                             bool legacy_bulk, size_t len, bool has_queued,
                             uint64_t peer_burst_us, uint64_t last_agg_us, uint64_t now,
                             unsigned bulk_wait_count, bool reenter = false) {
  if (!to_peer || !agreed || !agg_ready) return false;
  if (be201_tx) return reenter || agg_tx_flow_active(bulk_wait_count, peer_burst_us, now);
  return legacy_bulk || len >= 1200u || has_queued || within_us(now, last_agg_us, 500000);
}

// A timed-out flush can leave hardware frames in flight after stop().
inline bool uq_blocked_by_agg(bool be201_tx, bool agg_on, unsigned queued,
                              const uint8_t peer[6], bool data, const uint8_t *frame, size_t len) {
  return be201_tx && agg_on && queued && data && len >= 10 && !std::memcmp(frame + 4, peer, 6);
}

template<class Entry>
bool pending_peer_data(const Entry &f, const uint8_t *peer) {
  return f.data && !f.tx.finished() && f.frame.size() >= 10 && !std::memcmp(f.frame.data() + 4, peer, 6);
}

template<class Queue>
bool uq_has_pending_peer_data(const Queue &uq, const uint8_t *peer) {
  for (const auto &f : uq)
    if (pending_peer_data(f, peer)) return true;
  return false;
}

struct WaitFrame {
  std::vector<uint8_t> frame;
  uint64_t queued_us;
  uint32_t gen = 0;

  template<class Entry>
  void restore(Entry &entry) && {
    entry.frame = std::move(frame);
    entry.data = true;
    entry.queued_us = queued_us;
  }
};

template<class Queue, class Wait>
void requeue_agg_wait(Queue &uq, Wait &wait, unsigned &bulk_wait_count, const uint8_t *peer) {
  if (wait.empty()) return;
  size_t mgmt_end = 0;
  while (mgmt_end < uq.size() && !uq[mgmt_end].data) ++mgmt_end;
  size_t peer_tail = peer ? uq.size() : 0;
  while (peer_tail && !pending_peer_data(uq[peer_tail - 1], peer)) --peer_tail;
  const auto prefix = (std::max)(mgmt_end, peer_tail);
  const auto count = wait.size();
  while (!wait.empty()) {
    std::move(wait.back()).restore(uq.emplace_front());
    wait.pop_back();
  }
  bulk_wait_count = 0;
  // Move the entire prefix once, including management frames ahead of it.
  if (prefix) std::rotate(uq.begin(), uq.begin() + count, uq.begin() + count + prefix);
}

// A single of any Data subtype must follow the peer's older aggregate backlog.
template<class Queue, class Wait>
void before_single(Queue &uq, Wait &wait, unsigned &bulk_wait_count, const uint8_t *peer,
                   const uint8_t *frame, size_t len) {
  if (!wait.empty() && len >= 10 && (frame[0] & 0x0c) == 0x08 && !std::memcmp(frame + 4, peer, 6))
    requeue_agg_wait(uq, wait, bulk_wait_count, peer);
}

inline bool is_native_tid0_qos_data(const uint8_t *frame, size_t len) {
  if (len < 26 || (frame[0] & 0xccu) != 0x88u) return false;
  const size_t qos_off = (frame[1] & 3u) == 3u ? 30u : 24u;
  return len >= qos_off + 2u && (frame[qos_off] & 0x0fu) == 0;
}

template<class Queue>
bool uq_has_pending_native_tid0(const Queue &uq, const uint8_t *peer) {
  return std::any_of(uq.begin(), uq.end(), [&](const auto &f) {
    return pending_peer_data(f, peer) && is_native_tid0_qos_data(f.frame.data(), f.frame.size());
  });
}

template<class Queue>
bool uq_has_pending_ends_ba(const Queue &uq, const uint8_t *peer) {
  return std::any_of(uq.begin(), uq.end(), [&](const auto &f) {
    return f.ends_ba && !f.tx.finished() && f.frame.size() >= 10 && !std::memcmp(f.frame.data() + 4, peer, 6);
  });
}

template<class Queue, class Agg, class Stop>
void prepare_single(Queue &uq, Agg &agg, const uint8_t *frame, size_t len, Stop stop) {
  if (agg.step == Agg::Off) return;
  // Native TID 0 uses the client's sequence space, independent of the SCD ring.
  if (is_native_tid0_qos_data(frame, len) && !std::memcmp(frame + 4, agg.peer, 6)) {
    stop("native TID 0 QoS data frame"); // Also restores the backlog before this single.
    return;
  }
  before_single(uq, agg.wait, agg.bulk_wait_count, agg.peer, frame, len);
}

template<class Queue>
bool pending_delba(const Queue &uq) {
  return std::any_of(uq.begin(), uq.end(), [](const auto &f) { return f.ends_ba && !f.tx.finished(); });
}

// The shared data ring has 128 or 256 slots. Queue insertions and rotations
// can move entries, so keep occupancy here and the slot number on the frame.
class SlotOwnership {
  bool occupied[256]{};
  unsigned count = 0;

public:
  unsigned inflight() const { return count; }

  void release(awdl::UnicastRetry &tx) {
    if (tx.slot < 0 || tx.slot >= 256) return;
    if (occupied[tx.slot] && count) --count;
    occupied[tx.slot] = false;
    tx.slot = -1;
  }

  template<class Queue>
  bool submit(Queue &uq, int slot, awdl::UnicastRetry *owner, uint64_t &missing_status, uint64_t &gave_up) {
    if (slot < 0 || slot >= 256) {
      if (!owner) return false;
      // Already submitted. Retrying without a trackable status risks a duplicate.
      owner->abandon = true;
      ++missing_status;
      ++gave_up;
      return true;
    }
    // SSN reclamation can recycle a slot before the missing-status timeout.
    const bool reused = occupied[slot];
    if (reused) {
      for (auto &old : uq) {
        if (old.tx.slot != slot) continue;
        release(old.tx);
        old.tx.abandon = true;
        ++missing_status;
        ++gave_up;
        break;
      }
    }
    if (owner) { // Multicast reclaims the slot without taking a window credit.
      occupied[slot] = true;
      owner->slot = slot;
      ++count;
    }
    return reused;
  }
};

template<class Queue>
size_t expire_passive_mcast(Queue &queue, uint64_t now, uint64_t hold_us) {
  const size_t before = queue.size();
  while (!queue.empty() && now >= queue.front().queued_us && now - queue.front().queued_us >= hold_us)
    queue.pop_front();
  return before - queue.size();
}

template<class Queue>
size_t retire_finished(Queue &uq) {
  return std::erase_if(uq, [](const auto &f) { return f.tx.slot < 0 && f.tx.finished(); });
}

// Moving frames between the two queues preserves their combined count.
// Reset on each inbox drain, client completion or queue/address change.
class TxAdmissionBatch {
  size_t clients = 0;
  bool counted = false;

public:
  template<class Queue>
  bool try_admit(bool be201_tx, Queue &uq, size_t waiting, bool via_agg, size_t limit) {
    if (!be201_tx) return (via_agg ? waiting : uq.size()) < limit;
    if (!counted) {
      if (waiting >= limit) return false;
      if (uq.size() < limit - waiting) return true;
      retire_finished(uq);
      clients = waiting;
      for (const auto &f : uq)
        if (!f.internal_mgmt) ++clients;
      counted = true;
    }
    if (clients >= limit) return false;
    ++clients;
    return true;
  }
};

// Keep the common pump pass allocation-free, including on MSVC where an
// empty unordered_set allocates. No lookup needs access to the queue.
struct PeerBlockSet {
  uint64_t peers[8];
  size_t count = 0;
  std::optional<std::unordered_set<uint64_t>> spill;

  static uint64_t key(const uint8_t *peer) {
    uint64_t mac = 0;
    std::memcpy(&mac, peer, 6);
    return mac;
  }

  template<class Entry>
  void block(const Entry &f) {
    if (!f.data || f.frame.size() < 10 || f.tx.slot >= 0 || f.tx.finished()) return;
    const auto mac = key(f.frame.data() + 4);
    if (std::find(peers, peers + count, mac) != peers + count) return;
    if (count < 8) peers[count++] = mac;
    else {
      if (!spill) spill.emplace();
      spill->insert(mac);
    }
  }

  template<class Entry>
  bool blocked(const Entry &f) const {
    if (!count || !f.data || f.frame.size() < 10) return false;
    const auto mac = key(f.frame.data() + 4);
    return std::find(peers, peers + count, mac) != peers + count || (spill && spill->contains(mac));
  }
};

constexpr size_t kQueueLimit = 4096;
constexpr size_t kMgmtQueueReserve = 64;
constexpr size_t kCriticalDelbaLimit = 64;
// Independent of both RX teardown capacity and ordinary ADDBA traffic.
constexpr size_t kOriginatorDelbaLimit = 4;

// Valid for one pump pass after retirement. insert_mgmt keeps all DELBAs
// first, requeue_agg_wait preserves the management prefix, and submission
// never moves a frame. Expiry or slot reuse can still finish it mid-pass.
class PendingOriginatorDelbas {
  struct Pending {
    uint64_t mac;
    const awdl::UnicastRetry *tx;
  } peers[kOriginatorDelbaLimit];
  size_t count = 0;

public:
  template<class Queue>
  explicit PendingOriginatorDelbas(const Queue &uq) {
    for (size_t i = 0; i < uq.size() && count < kOriginatorDelbaLimit; ++i) {
      const auto &f = uq[i];
      if (!f.ends_ba && !f.critical_delba) break;
      if (f.ends_ba && !f.tx.finished() && f.frame.size() >= 10)
        peers[count++] = {PeerBlockSet::key(f.frame.data() + 4), &f.tx};
    }
  }

  template<class Entry>
  bool native_waits_for_delba(const Entry &f) const {
    if (!count || !f.data || !is_native_tid0_qos_data(f.frame.data(), f.frame.size())) return false;
    const auto mac = PeerBlockSet::key(f.frame.data() + 4);
    for (size_t i = 0; i < count; ++i)
      if (peers[i].mac == mac && !peers[i].tx->finished()) return true;
    return false;
  }
};

template<class Entry>
bool hold_for_visit_or_delba(bool mute_data, bool be201_tx, const PendingOriginatorDelbas &delbas, const Entry &f) {
  return (mute_data && f.data) || (be201_tx && delbas.native_waits_for_delba(f));
}

constexpr unsigned kBzPeers = 4;
// Setup may evict one station and retire every other TLC station before
// notices drain. Each original station can lose all eight RX agreements.
constexpr size_t kSetupDelbaReserve = kBzPeers * 8;
static_assert(kSetupDelbaReserve <= kCriticalDelbaLimit);

constexpr size_t kMaxTxFrameBytes = 4096;

inline bool valid_tx_frame(const uint8_t *frame, size_t len) {
  // Cap the entire client frame, including the header, before queuing.
  return len <= kMaxTxFrameBytes && hdrlen_80211(frame, len) != 0;
}

inline bool can_aggregate_data(const uint8_t *frame, size_t len) {
  // build_qos_data inserts two bytes at offset 24. Order would also require HT Control.
  return len >= 24 && len <= kMaxTxFrameBytes - 2 && frame[0] == 0x08 &&
         (frame[1] & 0x80u) == 0 && (frame[1] & 3u) != 3u &&
         (frame[1] & 0x04u) == 0 && (frame[22] & 0x0fu) == 0;
}

template<class Entry>
bool matches_rx_ba(const Entry &f, const uint8_t *peer, uint8_t tid) {
  return f.rx_ba_tid == tid && f.frame.size() >= 10 && !std::memcmp(f.frame.data() + 4, peer, 6);
}

template<class Queue, class Replaced>
bool mgmt_capacity(const Queue &uq, bool critical, size_t needed, Replaced replaced) {
  const size_t limit = critical ? kCriticalDelbaLimit : kMgmtQueueReserve;
  for (const auto &f : uq)
    if (f.internal_mgmt && !f.ends_ba && f.critical_delba == critical && !f.tx.finished() && !replaced(f) &&
        ++needed > limit) return false;
  return true;
}

template<class Queue>
bool mgmt_room(const Queue &uq) {
  return mgmt_capacity(uq, false, 1, [](const auto &) { return false; });
}

template<class Queue>
bool rx_ba_response_room(const Queue &uq, const uint8_t *peer, uint8_t tid, bool critical = false) {
  return mgmt_capacity(uq, critical, 1, [&](const auto &f) {
    return f.tx.slot < 0 && matches_rx_ba(f, peer, tid);
  });
}

template<class Queue>
bool rx_ba_admit_room(const Queue &uq) {
  // Making space for a station can close all eight TIDs of its predecessor.
  return mgmt_capacity(uq, true, 8, [](const auto &) { return false; });
}

template<class Queue>
bool setup_queue_ready(const Queue &uq, const uint8_t *dest, bool &switch_pending) {
  if (!pending_delba(uq) && !uq_has_pending_native_tid0(uq, dest) &&
      mgmt_capacity(uq, true, kSetupDelbaReserve, [](const auto &) { return false; })) return true;
  switch_pending = true; // The queue can take longer to drain than kTxBurstHoldUS.
  return false;
}

// Only one TX session can run at a time. Reserve its eventual teardown
// before setup, even if other legacy peers still have DELBAs outstanding.
template<class Queue>
bool legacy_setup_ready(const Queue &uq, const uint8_t *peer) {
  size_t pending = 0;
  for (const auto &f : uq) {
    if (!f.ends_ba || f.tx.finished()) continue;
    if (++pending >= kOriginatorDelbaLimit ||
        (f.frame.size() >= 10 && !std::memcmp(f.frame.data() + 4, peer, 6))) return false;
  }
  return true;
}

template<class Queue>
void insert_mgmt(Queue &uq, typename Queue::value_type next) {
  // FIFO within each tier, including retries in backoff. Client frames follow both.
  const bool teardown = next.critical_delba || next.ends_ba;
  auto pos = std::find_if(uq.begin(), uq.end(), [teardown](const auto &f) {
    return !f.critical_delba && !f.ends_ba && (teardown || !f.internal_mgmt);
  });
  uq.insert(pos, std::move(next));
}

template<class Queue>
bool enqueue_tx_delba(Queue &uq, const uint8_t *peer, const uint8_t *own,
                      uint16_t &mgmt_seq, uint64_t now) {
  if (uq_has_pending_ends_ba(uq, peer)) return true;
  if (!legacy_setup_ready(uq, peer)) return false;
  static constexpr uint8_t bssid[6] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};
  uint8_t delba[awdl::kDelbaLength];
  awdl::build_delba(delba, peer, own, bssid, 0, true, ++mgmt_seq);
  insert_mgmt(uq, {.frame = {delba, delba + sizeof(delba)}, .data = false, .queued_us = now,
                   .ends_ba = true, .internal_mgmt = true});
  return true;
}

template<class Queue>
void queue_tx_addba(Queue &uq, const uint8_t *ask, size_t len) {
  insert_mgmt(uq, {.frame = {ask, ask + len}, .data = false, .internal_mgmt = true, .tx_addba = true});
}

template<class Queue>
void cancel_tx_addba(Queue &uq) {
  for (auto &f : uq)
    if (f.tx_addba && f.tx.slot >= 0) f.superseded = true;
  std::erase_if(uq, [](const auto &f) { return f.tx_addba && f.tx.slot < 0; });
}

// Legacy keeps its existing fast restart for an already agreed session.
template<class Agg>
bool peer_delba_stops_tx(const Agg &agg, bool be201_tx) {
  return agg.delba && (agg.step == Agg::Asking || (be201_tx && agg.step == Agg::Agreed));
}

template<class Agg>
void reset_tx_negotiation(Agg &agg) {
  agg.step = Agg::Off;
  agg.addba_submitted = agg.answered = agg.refused = agg.delba = false;
}

template<class Agg>
void begin_tx_negotiation(Agg &agg, uint64_t now) {
  reset_tx_negotiation(agg);
  agg.step = Agg::Asking;
  agg.asks = 0;
  if (++agg.token == 0) ++agg.token;
  agg.ask_started_us = now;
  agg.last_ask_us = agg.rest_until_us = 0;
}

enum class AskTimeout { Pending, Cancel, Cooldown };

template<class Agg>
AskTimeout ask_timeout(const Agg &agg, uint64_t now) {
  if (agg.asks < awdl::kBaTxAskMax &&
      (!agg.ask_started_us || now - agg.ask_started_us < awdl::kBaTxAskTimeoutUS))
    return AskTimeout::Pending;
  // Legacy counts queued requests even when none reached the hardware.
  return agg.addba_submitted ? AskTimeout::Cooldown : AskTimeout::Cancel;
}

template<class Agg, class Device>
bool enable_tx_aggregation(Agg &agg, Device &dev, bool probe) {
  agg.direct = probe;
  if (dev.agg_enable(true)) {
    agg.answered = false;
    return true;
  }
  return false;
}

template<class Queue, class Agg>
bool end_tx_agreement(Queue &uq, const Agg &agg, const uint8_t *own, uint16_t &seq,
                      uint64_t now, bool be201_tx) {
  cancel_tx_addba(uq);
  if (agg.delba || agg.refused) return true;
  // Unsolicited DELBA can block Apple's RX BA during a BE201 direct retry.
  // Legacy still covers a submitted request whose acceptance may have been lost.
  const bool negotiated = agg.step == Agg::Agreed && !agg.direct;
  const bool pending = agg.step == Agg::Asking && (agg.answered || (!be201_tx && agg.addba_submitted));
  if (!negotiated && !pending) return true;
  return enqueue_tx_delba(uq, agg.peer, own, seq, now);
}

struct KeptSend {
  uint32_t check_gen = 0, latest_gen = 0;
  bool pending_new_send = false;
  bool armed = false, checking = false, rearm_on_ack = false;
  uint64_t base_frames = 0, base_acked = 0;

  // Demand can cross the threshold even when the software queue is full.
  void on_reenter() { pending_new_send = true; }

  // Sample the agreement before TxActivity::note refreshes its timestamp.
  void note_demand(uint64_t now, const TxActivity &activity, bool retained, bool hit) {
    const bool idle_peer = retained && !within_us(now, activity.peer_burst_us, kTxBurstHoldUS);
    if (idle_peer && hit) on_reenter();
  }

  uint32_t admit_wait_frame(unsigned queued) {
    if (!pending_new_send) return latest_gen;
    pending_new_send = false;
    ++latest_gen;
    // Earlier software backlog can still earn the agreement's first BA.
    if (!checking) {
      armed = true;
      if (!check_gen) check_gen = latest_gen;
    } else if (queued) {
      rearm_on_ack = true;
    }
    return latest_gen;
  }

  bool before_submit(unsigned queued, uint64_t frames, uint64_t acked, uint32_t gen) {
    if (!check_gen || gen < check_gen) return true;
    // An older generation may still be entirely in software. Check it first.
    // At the boundary, drain its hardware tail without losing zero-BA history.
    if (armed && gen > check_gen) check_gen = gen; // Skipped generations have no frames left.
    if (checking && gen > check_gen && queued) rearm_on_ack = true;
    if ((armed || rearm_on_ack) && queued) return false;
    rearm_on_ack = false;
    check_gen = gen;
    if (armed) {
      // This generation may earn the first BA before the next one drains.
      if (!acked && check_gen < latest_gen) {
        ++check_gen;
        return true;
      }
      armed = false;
      checking = acked != 0;
      if (checking) {
        base_frames = frames;
        base_acked = acked;
      }
    }
    if (!checking) check_gen = 0; // No BA history: stalled() covers the session.
    return true;
  }

  awdl::KeptSendCheck check(uint64_t frames, uint64_t acked, unsigned queued) {
    const auto result = awdl::ba_tx_kept_send_check(frames - base_frames - queued, acked - base_acked);
    if (result != awdl::KeptSendCheck::Wait) {
      checking = false;
      rearm_on_ack = false;
      armed = result == awdl::KeptSendCheck::Acked && check_gen < latest_gen;
      if (armed) ++check_gen;
      else check_gen = 0;
    }
    return result;
  }
};

// Credit quiet ticks between AP slots, but never let one batch trigger input.
// Local TX can break a pause. RX during a pause is buffered AP traffic.
template <bool count_while_paused>
struct SmallInputFilter {
  uint64_t last_sample_us = 0, budget = 0;
  uint64_t last_raw = 0, suppressed = 0, yield_resumed_us = 0;
  bool drop_first_after_resume = false;

  void on_resume(uint64_t now) {
    yield_resumed_us = now;
    drop_first_after_resume = true;
    budget = 0;
  }

  uint64_t sample(uint64_t now, bool paused, uint64_t raw, uint64_t drain_us = kRxBacklogDrainUS) {
    const bool drop = paused ? !count_while_paused
                             : drop_first_after_resume || within_us(now, yield_resumed_us, drain_us);
    if (raw < last_raw || drop) {
      suppressed = raw < last_raw ? raw : suppressed + (raw - last_raw);
      budget = 0;
    } else {
      const auto dt = last_sample_us && now >= last_sample_us ? now - last_sample_us : kYieldTickUS;
      budget = (std::min)(budget + small_frames_tick_cap(dt), kSmallBucketMax);
      const auto delta = raw - last_raw;
      const auto allow = (std::min)(delta, budget);
      suppressed += delta - allow;
      budget -= allow;
    }
    if (!paused) drop_first_after_resume = false;
    last_raw = raw;
    last_sample_us = now;
    return raw - suppressed;
  }
};

using TxInputFilter = SmallInputFilter<true>;
using RxBacklogFilter = SmallInputFilter<false>;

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

constexpr bool ll_should_update(bool changed, bool dirty, uint64_t now, uint64_t last_retry_us) {
  return changed || (dirty && now >= last_retry_us && now - last_retry_us >= 100000);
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

template<class Queue>
bool unsent_tx_addba(const Queue &uq, const uint8_t *peer) {
  return std::any_of(uq.begin(), uq.end(), [&](const auto &f) {
    return f.tx_addba && !f.tx.attempts && !f.tx.finished() && f.frame.size() >= 10 &&
           !std::memcmp(f.frame.data() + 4, peer, 6);
  });
}

template<class Agg, class Entry>
void note_tx_addba(Agg &agg, const Entry &f, uint64_t now, bool be201_tx) {
  if (!f.tx_addba || f.tx.slot < 0 || f.tx.attempts != 1) return;
  agg.addba_submitted = true;
  if (be201_tx) { // Legacy counts and paces requests at enqueue time.
    ++agg.asks;
    ++agg.asks_total;
    agg.last_ask_us = now;
  }
}

// Only the latest RX agreement state for this peer and TID may be retried.
// Keep in-flight slots until their status arrives. Recipient teardown never
// sets ends_ba, which would gate a new TX ADDBA.
template<class Queue>
void cancel_rx_ba(Queue &uq, const uint8_t peer[6], uint8_t tid, bool include_critical = true) {
  for (auto it = uq.begin(); it != uq.end();) {
    if ((include_critical || !it->critical_delba) && matches_rx_ba(*it, peer, tid)) {
      if (it->tx.slot < 0) {
        it = uq.erase(it);
        continue;
      }
      it->superseded = true;
    }
    ++it;
  }
}

template<class Queue>
void cancel_non_critical_rx_ba(Queue &uq, const uint8_t peer[6], uint8_t tid) {
  cancel_rx_ba(uq, peer, tid, /*include_critical=*/false);
}

template<class Queue>
bool queue_rx_ba(Queue &uq, const uint8_t *frame, size_t len, uint8_t tid, bool critical = false) {
  // Count replaceable entries before modifying the queue.
  if (!rx_ba_response_room(uq, frame + 4, tid, critical)) {
    // Even a decline may follow removal of the old BAID. Never retry its
    // acceptance, but preserve any critical recipient DELBA.
    cancel_non_critical_rx_ba(uq, frame + 4, tid);
    return false;
  }
  typename Queue::value_type next{};
  next.frame.assign(frame, frame + len);
  next.internal_mgmt = true;
  next.critical_delba = critical;
  next.rx_ba_tid = tid;
  cancel_rx_ba(uq, frame + 4, tid);
  insert_mgmt(uq, std::move(next));
  return true;
}

// Once a teardown spills, defer new agreements until the backlog drains.
// Thus at most the live RX agreements can spill (4 stations x 8 TIDs on Bz).
class RecipientDelbas {
  struct Notice {
    uint8_t peer[6], tid;
    bool matches(const uint8_t *addr, uint8_t t) const {
      return tid == t && !std::memcmp(peer, addr, 6);
    }
  };
  std::deque<Notice> pending;

public:
  template<class Queue>
  bool defer_addba(const Queue &uq, const uint8_t *peer, uint8_t tid) const {
    return !pending.empty() || std::any_of(uq.begin(), uq.end(), [&](const auto &f) {
      return f.critical_delba && (f.tx.slot >= 0 || !f.tx.finished()) && matches_rx_ba(f, peer, tid);
    });
  }

  void cancel(const uint8_t *peer, uint8_t tid) {
    std::erase_if(pending, [&](const Notice &n) { return n.matches(peer, tid); });
  }

  template<class Queue, class Send>
  void submit(Queue &uq, const uint8_t *peer, uint8_t tid, Send send) {
    if (pending.empty() && send(peer, tid)) return;
    if (!pending.empty()) cancel_non_critical_rx_ba(uq, peer, tid);
    for (const auto &n : pending)
      if (n.matches(peer, tid)) return;
    auto &n = pending.emplace_back();
    std::memcpy(n.peer, peer, 6);
    n.tid = tid;
  }

  template<class Send>
  void flush(Send send) {
    while (!pending.empty() && send(pending.front().peer, pending.front().tid))
      pending.pop_front();
  }
};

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

constexpr bool tx_queues_busy(bool may_send, bool inflight, bool unsent) {
  return inflight || (may_send && unsent);
}

// Channel changes can leave the listener queue intact. Retire stale work
// even while passive, but only fill the hardware window on an allowed channel.
template<class Queue, class Fill>
bool pump_unicast(Queue &uq, SlotOwnership &slots, uint64_t now, bool may_send,
                  uint64_t &missing_status, uint64_t &gave_up, Fill fill) {
  for (auto &f : uq) {
    auto &tx = f.tx;
    if (tx.status_missing(now)) {
      slots.release(tx);
      ++missing_status;
    } else {
      if (tx.slot >= 0 || tx.finished()) continue;
      const bool stale_delba = f.ends_ba && unsent_delba_expired(now, f.queued_us, tx.attempts);
      if (!stale_delba && (may_send || !tx.expired(now))) continue;
    }
    tx.abandon = true;
    ++gave_up;
  }
  const bool removed = retire_finished(uq) != 0;
  return (may_send && fill(now)) || removed;
}

constexpr unsigned filter_port(bool concurrent) { return concurrent ? 1u : 0u; }

// Only a sustained payload burst can claim the single listener TX queue.
// Keep this history independent of RX station lifetime and background ACKs.
struct TxDemand {
  // prune() drops ages >= window, so include exactly 100 ms.
  static constexpr uint64_t kWindowUS = 100000ull + 1;
  struct Peer {
    uint8_t mac[6]{};
    SlidingWeightWindow win;
    uint64_t last = 0, retry = 0;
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

  bool note(const uint8_t *mac, size_t len, uint64_t now, unsigned threshold = 24u) {
    if (len < 1200) return false;
    auto &p = find(mac);
    if (now < p.last) {
      p.win.reset();
      p.retry = 0;
    }
    p.last = now;
    if (now < p.retry) return false;
    return p.win.add(now, 1u, kWindowUS) >= threshold;
  }

  void failed(const uint8_t *mac, uint64_t now) {
    auto &p = find(mac);
    p.win.reset();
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
    p.win.reset();
    p.win.add(now, 24u, kWindowUS);
    p.last = p.retry = now;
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
