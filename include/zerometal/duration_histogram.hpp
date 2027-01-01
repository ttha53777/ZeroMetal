#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

#include "zerometal/clock.hpp"

namespace zerometal {

struct DurationSummary {
  std::chrono::microseconds p50;
  std::chrono::microseconds p99;
  std::chrono::microseconds max;

  friend bool operator==(const DurationSummary&, const DurationSummary&) = default;
};

/// Counts durations in a fixed amount of memory. Adding one does not allocate.
///
/// Percentiles are exact below 32 us, and above that up to 1/16 too high, never too low. Durations of more
/// than about 71 minutes count as that long.
class DurationHistogram {
 public:
  /// Fractions of a microsecond are dropped, and a negative duration counts as zero.
  void add(Duration duration) noexcept;

  [[nodiscard]] std::uint64_t count() const noexcept { return count_; }

  /// The value that `percent` of the durations do not exceed, by the nearest-rank method, or zero if there
  /// are none. `percent` is from 1 to 100.
  [[nodiscard]] std::chrono::microseconds percentile(unsigned int percent) const noexcept;

  [[nodiscard]] DurationSummary summary() const noexcept;

 private:
  static constexpr std::size_t bucket_count = 464;

  std::array<std::uint64_t, bucket_count> buckets_{};
  std::uint64_t count_ = 0;
  std::uint32_t max_ = 0;  ///< In microseconds, like the limits of the buckets.
};

}  // namespace zerometal
