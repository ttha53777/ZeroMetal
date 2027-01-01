#pragma once

#include <cstdint>
#include <optional>

#include "zerometal/clock.hpp"
#include "zerometal/observed_time.hpp"

namespace zerometal {

/// Decides from its counter whether a periodically sent value is fresh or stale.
///
/// A value is fresh until the counter has not changed for the timeout, whether because no value arrives or
/// because the same one is repeated. A value that is always late by the same time counts as fresh, and so
/// does a wrong one whose counter advances. Performs no I/O and reads no clock.
class ValueMonitor {
 public:
  /// Times must not decrease between calls. Like ObservedTime, counts the time between two calls for at most
  /// `max_step`. Throws std::invalid_argument if `timeout` or `max_step` is not positive.
  ValueMonitor(Duration timeout, Duration max_step, TimePoint start);

  /// Records the counter of a received value.
  void on_value(std::uint8_t counter, TimePoint now);

  /// False before the first value. A stale value becomes fresh again when its counter changes. Call
  /// periodically, so that no interval exceeds `max_step` in normal operation.
  [[nodiscard]] bool is_fresh(TimePoint now);

 private:
  struct LastChange {
    std::uint8_t counter;
    TimePoint time;  ///< In observed time.
  };

  Duration timeout_;
  ObservedTime observed_time_;
  std::optional<LastChange> last_change_;
};

}  // namespace zerometal
