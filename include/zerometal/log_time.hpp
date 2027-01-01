#pragma once

#include <chrono>

namespace zerometal {

/// A point in real time, as in the logs of can-utils. Not for control: the system clock can be set.
using LogTime = std::chrono::time_point<std::chrono::system_clock, std::chrono::microseconds>;

[[nodiscard]] inline LogTime log_time_now() {
  return std::chrono::time_point_cast<LogTime::duration>(std::chrono::system_clock::now());
}

}  // namespace zerometal
