// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstddef>
#include <cstdint>

/* Header length of an 802.11 frame, as net80211's ieee80211_get_hdrlen. */
inline size_t hdrlen_80211(const uint8_t *f, size_t len) {
  if (len < 10) return 0;
  const uint8_t type = f[0] & 0x0c;
  if (type == 0x04) { /* control */
    const uint8_t sub = f[0] & 0xf0;
    const size_t h = (sub == 0xc0 || sub == 0xd0) ? 10 : 16; /* CTS/ACK : RTS etc. */
    return h <= len ? h : 0;
  }
  size_t h = 24;
  if ((f[1] & 0x03) == 0x03) h += 6;       /* four addresses */
  if (type == 0x08 && (f[0] & 0x80)) h += 2; /* QoS data */
  if ((f[1] & 0x80) && type == 0x08 && (f[0] & 0x80)) h += 4; /* +HTC */
  return h <= len ? h : 0;
}
