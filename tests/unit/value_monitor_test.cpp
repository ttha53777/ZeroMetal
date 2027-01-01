#include "zerometal/value_monitor.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <stdexcept>

namespace {

using namespace std::chrono_literals;
using zerometal::Duration;
using zerometal::TimePoint;
using zerometal::ValueMonitor;

constexpr TimePoint start{};

TEST(ValueMonitor, IsNotFreshBeforeTheFirstValue) {
  ValueMonitor monitor{50ms, Duration::max(), start};
  EXPECT_FALSE(monitor.is_fresh(start));

  monitor.on_value(0, start + 1ms);
  EXPECT_TRUE(monitor.is_fresh(start + 1ms));
}

TEST(ValueMonitor, BecomesStaleWhenTheTimeoutIsReached) {
  ValueMonitor monitor{50ms, Duration::max(), start};
  monitor.on_value(7, start);

  EXPECT_TRUE(monitor.is_fresh(start + 49ms));
  EXPECT_FALSE(monitor.is_fresh(start + 50ms));
}

TEST(ValueMonitor, RepeatedCounterDoesNotRefresh) {
  ValueMonitor monitor{50ms, Duration::max(), start};
  for (auto time = start; time < start + 50ms; time += 10ms) {
    monitor.on_value(7, time);
    EXPECT_TRUE(monitor.is_fresh(time));
  }
  monitor.on_value(7, start + 50ms);
  EXPECT_FALSE(monitor.is_fresh(start + 50ms));
}

TEST(ValueMonitor, RecoversWhenTheCounterChanges) {
  ValueMonitor monitor{50ms, Duration::max(), start};
  monitor.on_value(7, start);
  ASSERT_FALSE(monitor.is_fresh(start + 1s));

  monitor.on_value(8, start + 1s);
  EXPECT_TRUE(monitor.is_fresh(start + 1s));
}

TEST(ValueMonitor, StaysFreshWhileTheCounterAdvancesAndWraps) {
  ValueMonitor monitor{50ms, Duration::max(), start};
  auto time = start;
  for (int i = 0; i < 600; ++i, time += 40ms) {
    monitor.on_value(static_cast<std::uint8_t>(i), time);
    ASSERT_TRUE(monitor.is_fresh(time + 39ms)) << i;
  }
}

TEST(ValueMonitor, DoesNotMistakeAPauseForAStaleValue) {
  ValueMonitor monitor{50ms, 15ms, start};
  monitor.on_value(7, start);

  EXPECT_TRUE(monitor.is_fresh(start + 1s));
  EXPECT_TRUE(monitor.is_fresh(start + 2s));
  EXPECT_TRUE(monitor.is_fresh(start + 3s));
  EXPECT_FALSE(monitor.is_fresh(start + 4s));
}

TEST(ValueMonitor, RejectsInvalidTimes) {
  EXPECT_THROW((ValueMonitor{0ms, 15ms, start}), std::invalid_argument);
  EXPECT_THROW((ValueMonitor{50ms, 0ms, start}), std::invalid_argument);
}

}  // namespace
