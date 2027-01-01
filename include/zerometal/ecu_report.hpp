#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace zerometal {

/// What an ECU process tells the runtime about itself from time to time. Never sent over the vehicle's
/// network.
struct EcuReport {
  std::uint64_t missed_deadlines;  ///< Since the start of the ECU.

  friend bool operator==(const EcuReport&, const EcuReport&) = default;
};

/// Writes a report as `missed-deadlines <number>`.
[[nodiscard]] std::string format_report(const EcuReport& report);

/// Inverse of format_report. Returns nullopt for anything else.
[[nodiscard]] std::optional<EcuReport> parse_report(std::string_view text);

}  // namespace zerometal
