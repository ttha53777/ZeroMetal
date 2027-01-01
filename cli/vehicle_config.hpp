#pragma once

#include <optional>
#include <string>
#include <vector>

#include "zerometal/ecu_id.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace zerometal::cli {

struct EcuConfig {
  std::string name;
  std::optional<EcuId> id;  ///< That of its heartbeats, or nullopt if it does not send those of ZeroMetal.
  std::string controller;   ///< A bundled one, whose executable is called `zerometal-<controller>`, or empty.
  std::string program;      ///< Path to a custom executable, or empty.
  /// Runs outside ZeroMetal, such as on a board connected to the interface. Has neither of the above.
  bool external = false;
  // GCC warns where these are left out of an initializer, unless they have a default.
  // NOLINTBEGIN(readability-redundant-member-init)
  /// The path and the arguments of an executable that does not know ZeroMetal, or empty.
  std::vector<std::string> command{};
  std::string interface{};  ///< Its own, from which a gateway forwards to the bus, or empty.
  // NOLINTEND(readability-redundant-member-init)

  /// Whether `boot` can talk to it other than over the bus. If not, its heartbeats tell its state.
  [[nodiscard]] bool has_messages() const { return !external && command.empty(); }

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
