#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "zerometal/clock.hpp"

namespace zerometal {

enum class FaultKind : std::uint8_t {
  crash,    ///< The ECU process is killed.
  mute,     ///< Every outgoing frame is discarded.
  freeze,   ///< Outgoing frames repeat earlier data, except for heartbeats.
  drop,     ///< A share of the outgoing frames is discarded.
  malform,  ///< A share of the outgoing frames loses its last data byte.
  delay,    ///< Every outgoing frame is held back for a fixed time.
  overrun,  ///< Every control cycle takes a fixed time longer.
};

/// A fault of one ECU, permanent from `time` on.
struct Fault {
  FaultKind kind;
  Duration time;              ///< Since the start of the ECU.
  std::uint32_t percent = 0;  ///< For drop and malform: the share of frames, from 1 to 100.
  Duration delay{};           ///< For delay and overrun: the added time.

  friend bool operator==(const Fault&, const Fault&) = default;
};

/// Parses `crash@<time>`, `mute@<time>`, `freeze@<time>`, `drop@<time>=<percent>%`,
/// `malform@<time>=<percent>%`, `delay@<time>=<duration>` or `overrun@<time>=<duration>`, such as
/// `drop@2s=30%`.
[[nodiscard]] std::optional<Fault> parse_fault(std::string_view text);

/// Parses the same without `@<time>`, such as `drop=30%`. The time of the result is not meaningful.
[[nodiscard]] std::optional<Fault> parse_fault_without_time(std::string_view text);

/// Inverse of parse_fault for the values it returns.
[[nodiscard]] std::string format_fault(const Fault& fault);

/// Inverse of parse_fault_without_time for the values it returns.
[[nodiscard]] std::string format_fault_without_time(const Fault& fault);

}  // namespace zerometal
