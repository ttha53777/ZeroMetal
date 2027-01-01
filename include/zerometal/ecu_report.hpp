#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "zerometal/fault.hpp"
#include "zerometal/log_time.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal {

/// The number of deadlines that an ECU has missed since its start.
struct MissedDeadlines {
  std::uint64_t total;

  friend bool operator==(const MissedDeadlines&, const MissedDeadlines&) = default;
};

/// What an ECU process tells the runtime about itself. Never sent over the vehicle's network.
struct EcuReport {
  LogTime time;  ///< When the ECU wrote the report.
  /// A state it entered, a fault that took effect, or missed deadlines.
  std::variant<EcuState, Fault, MissedDeadlines> content;

  friend bool operator==(const EcuReport&, const EcuReport&) = default;
};

/// Writes a report as the time in microseconds since 1970 and `state <state>`, `fault <fault>` or
/// `missed-deadlines <number>`.
[[nodiscard]] std::string format_report(const EcuReport& report);

/// Inverse of format_report. Returns nullopt for anything else.
[[nodiscard]] std::optional<EcuReport> parse_report(std::string_view text);

}  // namespace zerometal
