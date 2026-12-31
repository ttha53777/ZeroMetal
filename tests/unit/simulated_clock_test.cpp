#include "zerometal/simulated_clock.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <stdexcept>

namespace {

using namespace std::chrono_literals;
using zerometal::SimulatedClock;
using zerometal::TimePoint;

TEST(SimulatedClock, MovesOnlyWhenAdvanced) {
  SimulatedClock clock;
  EXPECT_EQ(clock.now(), TimePoint{});
  EXPECT_EQ(clock.now(), TimePoint{});

  clock.advance(10ms);
  clock.advance(0ns);
  clock.advance(1ns);

  EXPECT_EQ(clock.now(), TimePoint{10ms + 1ns});
}

TEST(SimulatedClock, RejectsMovingBackwards) {
  SimulatedClock clock;
  clock.advance(1ms);

  EXPECT_THROW(clock.advance(-1ns), std::invalid_argument);
  EXPECT_EQ(clock.now(), TimePoint{1ms});
}

}  // namespace
