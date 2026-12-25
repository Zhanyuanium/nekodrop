// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <cstddef>
#include <cstdint>

namespace sta_input {
// Count bursts of small, data-bearing unicast frames only (#695). Use IP
// lengths rather than Ethernet padding; never inspect or retain user data.
inline bool small_ip_data(const uint8_t *da, uint16_t ethertype, const uint8_t *ip, size_t len) {
  if (len > 256 - 14 || (da[0] & 1)) return false;
  const auto word = [](const uint8_t *p) { return unsigned(p[0]) * 256u + p[1]; };
  size_t hdr, bytes;
  uint8_t proto;
  if (ethertype == 0x0800) {
    if (len < 20 || (ip[0] >> 4) != 4 || (word(ip + 6) & 0x3fff)) return false;
    hdr = (ip[0] & 15u) * 4;
    bytes = word(ip + 2);
    if (hdr < 20 || bytes < hdr || bytes > len) return false;
    proto = ip[9];
  } else if (ethertype == 0x86dd) {
    if (len < 40 || (ip[0] >> 4) != 6) return false;
    hdr = 40;
    bytes = hdr + word(ip + 4);
    if (bytes > len) return false;
    proto = ip[6]; // Skip extension headers and fragments.
  } else {
    return false;
  }
  const auto *transport = ip + hdr;
  const size_t remaining = bytes - hdr;
  if (proto == 6 && remaining >= 20) {
    const size_t tcp = (transport[12] >> 4) * 4;
    return tcp >= 20 && remaining > tcp; // not a pure ACK
  }
  if (proto == 17 && remaining > 8 && word(transport + 4) == remaining) {
    return word(transport) != 5353 && word(transport + 2) != 5353;
  }
  return false;
}

inline bool small_eth_data(const uint8_t *frame, size_t len) {
  if (len < 14) return false;
  const uint16_t ethertype = (frame[12] << 8) | frame[13];
  return small_ip_data(frame, ethertype, frame + 14, len - 14);
}
} // namespace sta_input
