#include "zerometal/periodic_schedule.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <stdexcept>

namespace {

using namespace std::chrono_literals;
using zerometal::PeriodicSchedule;
using zerometal::TimePoint;

TEST(PeriodicSchedule, KeepsFixedGridRegardlessOfCycleDuration) {
  PeriodicSchedule schedule{TimePoint{5ms}, 10ms};

  EXPECT_EQ(schedule.next(TimePoint{6ms}), TimePoint{15ms});
  EXPECT_EQ(schedule.next(TimePoint{24ms}), TimePoint{25ms});
  EXPECT_EQ(schedule.next(TimePoint{35ms}), TimePoint{35ms});
  EXPECT_EQ(schedule.missed_deadlines(), 0U);
}

TEST(PeriodicSchedule, RunsLateCycleAtOnce) {
  PeriodicSchedule schedule{TimePoint{}, 10ms};

  EXPECT_EQ(schedule.next(TimePoint{12ms}), TimePoint{10ms});
  EXPECT_EQ(schedule.missed_deadlines(), 1U);
  EXPECT_EQ(schedule.next(TimePoint{13ms}), TimePoint{20ms});
  EXPECT_EQ(schedule.missed_deadlines(), 1U);
}

TEST(PeriodicSchedule, SkipsCyclesAfterLongOverrun) {
  PeriodicSchedule schedule{TimePoint{}, 10ms};

  // The starts at 10, 20 and 30 ms were missed; only the last of them is run.
  EXPECT_EQ(schedule.next(TimePoint{35ms}), TimePoint{30ms});
  EXPECT_EQ(schedule.missed_deadlines(), 3U);
  EXPECT_EQ(schedule.next(TimePoint{36ms}), TimePoint{40ms});
}

TEST(PeriodicSchedule, RejectsNonPositivePeriod) {
  EXPECT_THROW((PeriodicSchedule{TimePoint{}, 0ns}), std::invalid_argument);
}

}  // namespace
