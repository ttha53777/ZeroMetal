#pragma once

#include <algorithm>

#include "zerometal/clock.hpp"

namespace zerometal {

/// Time as experienced by a periodic observer: an interval between two observations counts for at most
/// `max_step`. An observer that was paused therefore does not mistake its own absence for the silence
/// of others, while repeated pauses can delay a timeout but never prevent it.
class ObservedTime {
 public:
  /// `max_step` must be positive.
  ObservedTime(TimePoint start, Duration max_step) noexcept
      : last_observation_{start}, now_{start}, max_step_{max_step} {}

  /// Records an observation at `real_now`, which must not decrease, and returns the observed time.
  TimePoint advance(TimePoint real_now) noexcept {
    now_ += std::min(real_now - last_observation_, max_step_);
    last_observation_ = real_now;
    return now_;
  }

 private:
  TimePoint last_observation_;
  TimePoint now_;
  Duration max_step_;
};

}  // namespace zerometal
