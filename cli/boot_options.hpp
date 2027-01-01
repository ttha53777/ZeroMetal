#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "checks.hpp"
#include "vehicle_config.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/fault.hpp"

namespace zerometal::cli {

struct EcuFault {
  std::string ecu;
  Fault fault;

  friend bool operator==(const EcuFault&, const EcuFault&) = default;
};

/// Also used by other commands, each of which ignores what does not apply to it.
struct BootOptions {
  std::string interface = "vcan0";
  std::optional<Duration> duration;  ///< Without one, runs until interrupted.
  VehicleConfig vehicle = built_in_vehicle();
  std::vector<EcuFault> faults;
  std::vector<Check> checks;
  std::string recording;  ///< The file that `boot` writes or `trace` reads, or empty.
  std::string events;     ///< The file to which `boot` writes events, or empty.
  std::string captures;   ///< The directory in which every ECU writes its capture, or empty.
};

/// Parses a fault as described for parse_fault(), with `:<ecu>` after its kind, such as
/// `drop:braking@2s=30%`. Returns nullopt if it is malformed or the vehicle has no such ECU.
[[nodiscard]] std::optional<EcuFault> parse_ecu_fault(std::string_view text, const VehicleConfig& vehicle);

/// Describes why a fault of this kind is not possible in an ECU, or returns nullopt if it is.
[[nodiscard]] std::optional<std::string> reason_against(FaultKind fault, const EcuConfig& ecu);

/// Describes why the interfaces do not fit together, the faults cannot all be injected or the checks cannot
/// all pass, or returns nullopt if there is no such problem.
[[nodiscard]] std::optional<std::string> find_conflict(const BootOptions& options);

}  // namespace zerometal::cli
