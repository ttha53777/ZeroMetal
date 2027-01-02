#pragma once

#include <optional>
#include <vector>

#include "event.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/log_time.hpp"

namespace zerometal::cli {

/// A moment on both clocks.
struct Moment {
  TimePoint steady;
  LogTime system;
};

/// Reads both clocks, or only the first if this process was interrupted in between.
struct ClockReading {
  TimePoint steady;
  std::optional<LogTime> system;
};
[[nodiscard]] ClockReading read_clocks();

/// Notices what makes the times of a run unreliable, in a loop that should run at regular intervals.
///
/// If the loop runs much later than it meant to, the ECUs probably did not run either, and what they did late
/// says nothing about them. If the system clock is set, the time between two events that were recorded with
/// it is wrong.
class MachineMonitor {
 public:
  explicit MachineMonitor(const ClockReading& start) : last_{start.steady} { keep(start); }

  /// Called in every step of the loop, which meant to sleep for `expected` since the last one.
  [[nodiscard]] std::vector<Event> step(const ClockReading& now, Duration expected);

 private:
  void keep(const ClockReading& reading);

  TimePoint last_;
  std::optional<Moment> reference_;  ///< The last moment at which both clocks were read.
};

}  // namespace zerometal::cli
