// SPDX-License-Identifier: GPL-2.0-only
#pragma once

namespace iwx_listener {

enum class State { Absent, PhyOnly, Up };

/* Any remaining listener object, even after a partial teardown, blocks a
 * client activation. Only PHY 0 may coexist with that transition. */
constexpr State state(bool phy, bool listener_objects) {
  return listener_objects ? State::Up : phy ? State::PhyOnly : State::Absent;
}

constexpr bool may_activate_client(State listener) { return listener != State::Up; }

} // namespace iwx_listener
