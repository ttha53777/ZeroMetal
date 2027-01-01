#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

#include "zerometal/can_frame.hpp"

namespace zerometal {

/// A point in real time, as in the logs of can-utils. Not for control: the system clock can be set.
using LogTime = std::chrono::time_point<std::chrono::system_clock, std::chrono::microseconds>;

struct TimedFrame {
  LogTime time;
  CanFrame frame;

  friend bool operator==(const TimedFrame&, const TimedFrame&) = default;
};

/// Writes a frame as a line of the log format of `candump -l`, without the line end, such as
/// `(1436509052.249713) vcan0 123#DEADBEEF`. The time must not be before 1970.
[[nodiscard]] std::string format_log_line(const TimedFrame& entry, std::string_view interface);

/// Reads such a line; the interface is ignored. Returns nullopt if it is malformed or has a frame that
/// CanFrame cannot represent, such as one with an extended identifier.
[[nodiscard]] std::optional<TimedFrame> parse_log_line(std::string_view line);

}  // namespace zerometal
