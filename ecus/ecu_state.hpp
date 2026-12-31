#pragma once

#include "zerometal/protocol.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace zerometal::ecus {

/// The state an ECU publishes, given the state of its own safety monitoring.
[[nodiscard]] constexpr EcuState to_ecu_state(SafetyState state) noexcept {
  switch (state) {
    case SafetyState::init:
      return EcuState::starting;
    case SafetyState::nominal:
      return EcuState::operational;
    case SafetyState::safe_state_requested:
      break;
  }
  return EcuState::safe_state;
}

}  // namespace zerometal::ecus
