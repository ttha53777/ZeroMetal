#pragma once

#include "zerometal/clock.hpp"

namespace zerometal {

/// Clock that starts at the epoch and moves only when told to. Not thread-safe.
class SimulatedClock final : public Clock {
 public:
  [[nodiscard]] TimePoint now() const noexcept override { return now_; }

  /// Moves time forward. Throws std::invalid_argument if `step` is negative.
  void advance(Duration step);

 private:
  TimePoint now_;
};

}  // namespace zerometal
