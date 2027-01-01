#pragma once

#include <string>
#include <vector>

#include "zerometal/ecu_id.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace zerometal::cli {

struct EcuConfig {
  std::string name;
  EcuId id;
  std::string controller;  ///< The executable is called `zerometal-<controller>`.

  friend bool operator==(const EcuConfig&, const EcuConfig&) = default;
};

/// The ECUs of a vehicle, in the order they are started, and the timeouts they all use.
struct VehicleConfig {
  std::vector<EcuConfig> ecus;
  SafetyTimeouts timeouts;
};

/// The vehicle used when none is configured.
[[nodiscard]] VehicleConfig built_in_vehicle();

}  // namespace zerometal::cli
