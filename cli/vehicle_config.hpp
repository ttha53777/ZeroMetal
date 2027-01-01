#pragma once

#include <string>
#include <vector>

#include "zerometal/ecu_id.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace zerometal::cli {

struct EcuConfig {
  std::string name;
  EcuId id;
  std::string controller;  ///< A bundled one, whose executable is called `zerometal-<controller>`, or empty.
  std::string program;     ///< Path to a custom executable, or empty.
  /// Runs outside ZeroMetal, such as on a board connected to the interface. Has neither of the above.
  bool external = false;

  friend bool operator==(const EcuConfig&, const EcuConfig&) = default;
};

/// The ECUs of a vehicle, in the order they are started, and the timeouts they all use.
struct VehicleConfig {
  std::vector<EcuConfig> ecus;
  SafetyTimeouts timeouts;
};

/// The name of an ECU, or `ECU <id>` if it is not part of the vehicle.
[[nodiscard]] std::string name_of(EcuId id, const VehicleConfig& vehicle);

/// The vehicle used when none is configured.
[[nodiscard]] VehicleConfig built_in_vehicle();

}  // namespace zerometal::cli
