#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "zerometal/duration_histogram.hpp"
#include "zerometal/fault.hpp"
#include "zerometal/log_time.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal {

/// The number of deadlines that an ECU has missed since its start.
struct MissedDeadlines {
  std::uint64_t total;

  friend bool operator==(const MissedDeadlines&, const MissedDeadlines&) = default;
};

/// How punctual the control cycles of an ECU have been since its start.
struct CycleTiming {
  std::uint64_t cycles;
  DurationSummary start_delay;  ///< From the time at which a cycle should have started until it did.
  DurationSummary duration;     ///< From the start of a cycle until its work was done.

  friend bool operator==(const CycleTiming&, const CycleTiming&) = default;
};

/// The frames that the gateway of an ECU has handled since its start. Sent first when it is ready.
struct ForwardedFrames {
  std::uint64_t from_ecu;     ///< Received from the ECU, before faults.
  std::uint64_t to_ecu;       ///< Passed on to the ECU.
  std::uint64_t lost;         ///< In either direction, without a fault that asked for it.
  std::uint64_t unsupported;  ///< From the ECU, of a kind that CanFrame cannot represent. Not passed on.

  friend bool operator==(const ForwardedFrames&, const ForwardedFrames&) = default;
};

/// What an ECU process, or its gateway, tells the runtime about itself. Never sent over the vehicle's
/// network.
struct EcuReport {
  LogTime time;  ///< When the ECU wrote the report.
  /// A state it entered, a fault that took effect, missed deadlines, timing or forwarded frames.
  std::variant<EcuState, Fault, MissedDeadlines, CycleTiming, ForwardedFrames> content;

  friend bool operator==(const EcuReport&, const EcuReport&) = default;
};

/// Writes a report as the time in microseconds since 1970 and `state <state>`, `fault <fault>`,
/// `missed-deadlines <number>`, `timing <cycles>` followed by the p50, p99 and maximum of the start delay
/// and of the duration, in microseconds, or `forwarded` and the four numbers in the order of ForwardedFrames.
[[nodiscard]] std::string format_report(const EcuReport& report);

/// Inverse of format_report. Returns nullopt for anything else.
[[nodiscard]] std::optional<EcuReport> parse_report(std::string_view text);

}  // namespace zerometal
