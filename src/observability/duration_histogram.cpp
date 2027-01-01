#include "zerometal/duration_histogram.hpp"

#include <algorithm>
#include <bit>
#include <limits>

namespace zerometal {
namespace {

// Values below `exact_values` have a bucket each. Above, every power of two is split into
// `buckets_per_power`.
constexpr std::uint32_t buckets_per_power = 16;
constexpr std::uint32_t exact_values = 2 * buckets_per_power;
constexpr int exact_bits = std::bit_width(exact_values - 1);

constexpr std::size_t bucket_of(std::uint32_t value) {
  if (value < exact_values) {
    return value;
  }
  const int shift = std::bit_width(value) - exact_bits;
  return exact_values + (static_cast<std::size_t>(shift - 1) * buckets_per_power) +
         ((value >> shift) - buckets_per_power);
}

/// The highest value in a bucket.
constexpr std::uint64_t limit_of(std::size_t bucket) {
  if (bucket < exact_values) {
    return bucket;
  }
  const std::size_t position = bucket - exact_values;
  const std::uint64_t first = (position % buckets_per_power) + buckets_per_power;
  return ((first + 1) << (position / buckets_per_power + 1)) - 1;
}

constexpr std::uint32_t max_value = std::numeric_limits<std::uint32_t>::max();
static_assert(limit_of(bucket_of(max_value)) == max_value);

}  // namespace

void DurationHistogram::add(Duration duration) noexcept {
  static_assert(bucket_of(max_value) == bucket_count - 1);
  const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(duration).count();
  const auto value = static_cast<std::uint32_t>(
      std::clamp<std::chrono::microseconds::rep>(elapsed, 0, std::chrono::microseconds::rep{max_value}));
  ++buckets_.at(bucket_of(value));
  ++count_;
  max_ = std::max(max_, value);
}

std::chrono::microseconds DurationHistogram::percentile(unsigned int percent) const noexcept {
  constexpr std::uint64_t whole = 100;
  const std::uint64_t rank = (count_ * percent + whole - 1) / whole;
  std::uint64_t counted = 0;
  for (std::size_t bucket = 0; bucket < bucket_count; ++bucket) {
    counted += buckets_.at(bucket);
    if (counted >= rank) {
      return std::chrono::microseconds{std::min<std::uint64_t>(limit_of(bucket), max_)};
    }
  }
  return std::chrono::microseconds{max_};
}

DurationSummary DurationHistogram::summary() const noexcept {
  constexpr unsigned int median = 50;
  constexpr unsigned int high = 99;
  return {.p50 = percentile(median), .p99 = percentile(high), .max = std::chrono::microseconds{max_}};
}

}  // namespace zerometal
