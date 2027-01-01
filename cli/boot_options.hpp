#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "zerometal/clock.hpp"
#include "zerometal/fault.hpp"

namespace zerometal::cli {

struct EcuFault {
  std::string ecu;
  Fault fault;

  friend bool operator==(const EcuFault&, const EcuFault&) = default;
};

struct BootOptions {
  std::string interface;
  std::optional<Duration> duration;
  std::vector<EcuFault> faults;
};

/// Parses a fault as described for parse_fault(), with `:<ecu>` after its kind, such as
/// `drop:braking@2s=30%`. Returns nullopt if it is malformed or the vehicle has no such ECU.
[[nodiscard]] std::optional<EcuFault> parse_ecu_fault(std::string_view text);

/// Describes why the faults cannot all be injected, or returns nullopt if they can.
[[nodiscard]] std::optional<std::string> find_conflict(const BootOptions& options);

}  // namespace zerometal::cli
