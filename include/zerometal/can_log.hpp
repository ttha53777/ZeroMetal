#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "zerometal/can_frame.hpp"
#include "zerometal/log_time.hpp"

namespace zerometal {

struct TimedFrame {
  LogTime time;
  CanFrame frame;

  friend bool operator==(const TimedFrame&, const TimedFrame&) = default;
};

/// Writes a frame as `<identifier>#<data>` in hexadecimal digits, such as `123#DEADBEEF`.
[[nodiscard]] std::string format_frame(const CanFrame& frame);

/// Inverse of format_frame. Also accepts small letters. Returns nullopt for anything else.
[[nodiscard]] std::optional<CanFrame> parse_frame(std::string_view text);

/// Writes a frame as a line of the log format of `candump -l`, without the line end, such as
/// `(1436509052.249713) vcan0 123#DEADBEEF`. The time must not be before 1970.
[[nodiscard]] std::string format_log_line(const TimedFrame& entry, std::string_view interface);

/// Reads such a line; the interface is ignored. Returns nullopt if it is malformed or has a frame that
/// CanFrame cannot represent, such as one with an extended identifier.
[[nodiscard]] std::optional<TimedFrame> parse_log_line(std::string_view line);

}  // namespace zerometal
