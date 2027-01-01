#pragma once

#include <array>
#include <chrono>
#include <string_view>

#include "zerometal/ecu_id.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace zerometal::ecus {

struct VehicleEcu {
  EcuId id;
  std::string_view name;  ///< The executable is called `zerometal-<name>`.
};

/// Every ECU of the vehicle, in the order they are started.
inline constexpr std::array vehicle{VehicleEcu{.id = EcuId::safety, .name = "safety"},
                                    VehicleEcu{.id = EcuId::braking, .name = "braking"},
                                    VehicleEcu{.id = EcuId::propulsion, .name = "propulsion"}};

/// The ECUs that the safety ECU monitors.
inline constexpr std::array monitored_ecus{EcuId::braking, EcuId::propulsion};

/// Initial targets from docs/roadmap.md; not derived from measurements.
inline constexpr SafetyTimeouts safety_timeouts{.startup = std::chrono::milliseconds{500},
                                                .heartbeat = std::chrono::milliseconds{60}};

}  // namespace zerometal::ecus
