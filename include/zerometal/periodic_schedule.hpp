#pragma once

#include <cstdint>

#include "zerometal/clock.hpp"

namespace zerometal {

/// Computes the start times of a periodic task on a fixed grid, so that delays do not accumulate.
class PeriodicSchedule {
 public:
  /// The first cycle starts at `start`. Throws std::invalid_argument if `period` is not positive.
  PeriodicSchedule(TimePoint start, Duration period);

  /// Returns when the next cycle starts, given that the current one finished at `now`. After an
  /// overrun this is the latest start time already passed: the cycle runs at once, and any earlier
  /// ones are skipped rather than run in a burst.
  TimePoint next(TimePoint now) noexcept;

  /// Number of start times that passed before the preceding cycle had finished.
  [[nodiscard]] std::uint64_t missed_deadlines() const noexcept { return missed_deadlines_; }

 private:
  TimePoint cycle_start_;
  Duration period_;
  std::uint64_t missed_deadlines_ = 0;
};

}  // namespace zerometal
