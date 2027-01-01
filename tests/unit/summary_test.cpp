#include "summary.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <stdexcept>
#include <vector>

namespace {

using namespace std::chrono_literals;
using zerometal::Duration;
using zerometal::benchmarks::summarize;
using zerometal::benchmarks::Summary;

TEST(Summarize, UsesNearestRank) {
  std::vector<Duration> samples;
  for (auto value = 200ms; value > 0ms; value -= 1ms) {
    samples.emplace_back(value);
  }
  EXPECT_EQ(summarize(samples), (Summary{.count = 200, .p50 = 100ms, .p99 = 198ms, .max = 200ms}));
}

TEST(Summarize, HandlesFewSamples) {
  EXPECT_EQ(summarize({7ms}), (Summary{.count = 1, .p50 = 7ms, .p99 = 7ms, .max = 7ms}));
  EXPECT_EQ(summarize({3ms, 1ms, 2ms}), (Summary{.count = 3, .p50 = 2ms, .p99 = 3ms, .max = 3ms}));
}

TEST(Summarize, RejectsNoSamples) { EXPECT_THROW(static_cast<void>(summarize({})), std::invalid_argument); }

}  // namespace
