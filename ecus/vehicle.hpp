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

/// Every ECU of the built-in vehicle, in the order they are started.
inline constexpr std::array vehicle{VehicleEcu{.id = EcuId::safety, .name = "safety"},
                                    VehicleEcu{.id = EcuId::braking, .name = "braking"},
                                    VehicleEcu{.id = EcuId::propulsion, .name = "propulsion"}};

/// The controllers that come with ZeroMetal. Each has an executable called `zerometal-<controller>`.
inline constexpr std::array<std::string_view, 4> controllers{"safety", "braking", "propulsion", "plant"};

/// The executable that watches all the other ECUs, which in turn watch it.
inline constexpr std::string_view safety_controller = "safety";

/// The executable that stands for the driver and the motion of the vehicle. It has no safe state.
inline constexpr std::string_view plant_controller = "plant";

/// The ECUs that the safety ECU monitors.
inline constexpr std::array monitored_ecus{EcuId::braking, EcuId::propulsion};

/// Initial targets from docs/roadmap.md; not derived from measurements. The step
/// allows for jitter in the 10 ms control period.
inline constexpr SafetyTimeouts safety_timeouts{.startup = std::chrono::milliseconds{500},
                                                .heartbeat = std::chrono::milliseconds{60},
                                                .max_step = std::chrono::milliseconds{15}};

}  // namespace zerometal::ecus
