#include "summary.hpp"

#include <algorithm>
#include <stdexcept>

namespace zerometal::benchmarks {

Summary summarize(std::vector<Duration> samples) {
  if (samples.empty()) {
    throw std::invalid_argument{"summarize: no samples"};
  }
  std::ranges::sort(samples);
  const auto percentile = [&](std::size_t percent) {
    const std::size_t rank = (samples.size() * percent + 99) / 100;  // Rounded up; starts at one.
    return samples[rank - 1];
  };
  return {.count = samples.size(), .p50 = percentile(50), .p99 = percentile(99), .max = samples.back()};
}

}  // namespace zerometal::benchmarks
