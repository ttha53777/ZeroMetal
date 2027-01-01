#include "zerometal/duration_histogram.hpp"

#include <gtest/gtest.h>

#include <chrono>

namespace {

using namespace std::chrono_literals;
using zerometal::DurationHistogram;
using zerometal::DurationSummary;

TEST(DurationHistogram, IsZeroWhenEmpty) {
  const DurationHistogram histogram;
  EXPECT_EQ(histogram.count(), 0U);
  EXPECT_EQ(histogram.summary(), (DurationSummary{.p50 = 0us, .p99 = 0us, .max = 0us}));
}

TEST(DurationHistogram, UsesTheNearestRank) {
  DurationHistogram histogram;
  for (int i = 1; i <= 10; ++i) {
    histogram.add(std::chrono::microseconds{i});
  }
  EXPECT_EQ(histogram.count(), 10U);
  EXPECT_EQ(histogram.percentile(1), 1us);
  EXPECT_EQ(histogram.percentile(50), 5us);
  EXPECT_EQ(histogram.percentile(51), 6us);
  EXPECT_EQ(histogram.percentile(99), 10us);
  EXPECT_EQ(histogram.percentile(100), 10us);
}

TEST(DurationHistogram, ARareLongDurationOnlyChangesTheMaximum) {
  DurationHistogram histogram;
  for (int i = 0; i < 999; ++i) {
    histogram.add(20us);
  }
  histogram.add(150ms);
  EXPECT_EQ(histogram.summary(), (DurationSummary{.p50 = 20us, .p99 = 20us, .max = 150ms}));
}

TEST(DurationHistogram, PercentilesAreNeverTooLowAndAtMostASixteenthTooHigh) {
  // From exact values across every power of two up to the longest duration, including both sides of each.
  for (std::chrono::microseconds::rep power = 1; power < (std::chrono::microseconds::rep{1} << 32);
       power *= 2) {
    for (const auto value : {power - 1, power, power + power / 3}) {
      DurationHistogram histogram;
      histogram.add(std::chrono::microseconds{value});
      histogram.add(2h);  // Keeps the maximum from limiting the result.
      const auto result = histogram.percentile(50).count();
      EXPECT_GE(result, value);
      EXPECT_LE(result, value + value / 16);
    }
  }
}

TEST(DurationHistogram, LimitsWhatItCannotRepresent) {
  DurationHistogram histogram;
  histogram.add(-5ms);
  EXPECT_EQ(histogram.summary().max, 0us);
  histogram.add(1999ns);
  EXPECT_EQ(histogram.summary().max, 1us);
  histogram.add(100h);
  EXPECT_EQ(histogram.summary().max, 4294967295us);
}

}  // namespace
