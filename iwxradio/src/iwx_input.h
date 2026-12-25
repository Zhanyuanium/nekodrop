// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "sta_input.h"

namespace iwx_input {
constexpr uint64_t kFrames = 5;
inline bool small_data(const uint8_t *f, size_t n) {
  return sta_input::small_eth_data(f, n);
}
} // namespace iwx_input
