#pragma once

#include <cstddef>
#include <vector>

#include "zerometal/clock.hpp"

namespace zerometal::benchmarks {

struct Summary {
  std::size_t count;
  Duration p50;
  Duration p99;
  Duration max;

  friend bool operator==(const Summary&, const Summary&) = default;
};

/// Percentiles use the nearest-rank method, so each is one of the samples. Throws
/// std::invalid_argument if there are none.
[[nodiscard]] Summary summarize(std::vector<Duration> samples);

}  // namespace zerometal::benchmarks
