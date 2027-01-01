#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "zerometal/clock.hpp"

namespace zerometal::cli {

enum class FaultKind : std::uint8_t {
  crash,  ///< The ECU process is killed.
  mute,   ///< The ECU keeps running, but its outgoing frames are discarded.
};

struct Fault {
  FaultKind kind;
  std::string ecu;
  Duration time;  ///< Since the vehicle started.

  friend bool operator==(const Fault&, const Fault&) = default;
};

struct BootOptions {
  std::string interface;
  std::optional<Duration> duration;
  std::vector<Fault> faults;
};

/// Parses `<kind>:<ecu>@<time>`, such as `crash:braking@2s`. Returns nullopt if it is malformed or the
/// vehicle has no such ECU.
[[nodiscard]] std::optional<Fault> parse_fault(std::string_view text);

/// Describes why the faults cannot all be injected, or returns nullopt if they can.
[[nodiscard]] std::optional<std::string> find_conflict(const BootOptions& options);

}  // namespace zerometal::cli
