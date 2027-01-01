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
  drop,     ///< A share of the outgoing frames is discarded.
  malform,  ///< A share of the outgoing frames loses its last data byte.
  delay,    ///< Every outgoing frame is held back for a fixed time.
};

/// A fault of one ECU, permanent from `time` on.
struct Fault {
  FaultKind kind;
  Duration time;              ///< Since the start of the ECU.
  std::uint32_t percent = 0;  ///< For drop and malform: the share of frames, from 1 to 100.
  Duration delay{};           ///< For delay.

  friend bool operator==(const Fault&, const Fault&) = default;
};

/// Parses `crash@<time>`, `mute@<time>`, `drop@<time>=<percent>%`, `malform@<time>=<percent>%` or
/// `delay@<time>=<duration>`, such as `drop@2s=30%`.
[[nodiscard]] std::optional<Fault> parse_fault(std::string_view text);

/// Inverse of parse_fault for the values it returns.
[[nodiscard]] std::string format_fault(const Fault& fault);

}  // namespace zerometal
