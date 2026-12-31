#pragma once

#include <chrono>

namespace zerometal {

using Duration = std::chrono::nanoseconds;
/// A point in monotonic time. Only differences between points are meaningful.
using TimePoint = std::chrono::time_point<std::chrono::steady_clock, Duration>;

/// Source of the current time. Successive calls to now() never go backwards.
class Clock {
 public:
  Clock(const Clock&) = delete;
  Clock& operator=(const Clock&) = delete;
  Clock(Clock&&) = delete;
  Clock& operator=(Clock&&) = delete;
  virtual ~Clock() = default;

  [[nodiscard]] virtual TimePoint now() const noexcept = 0;

 protected:
  Clock() = default;
};

}  // namespace zerometal
