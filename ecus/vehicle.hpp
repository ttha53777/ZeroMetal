#pragma once

#include <array>
#include <chrono>

#include "zerometal/ecu_id.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace zerometal::ecus {

/// The ECUs that the safety ECU monitors.
inline constexpr std::array monitored_ecus{EcuId::braking, EcuId::propulsion};

/// Initial targets from docs/roadmap.md; not derived from measurements.
inline constexpr SafetyTimeouts safety_timeouts{.startup = std::chrono::milliseconds{500},
                                                .heartbeat = std::chrono::milliseconds{60}};

}  // namespace zerometal::ecus
