#include "machine_monitor.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <variant>

namespace {

using namespace std::chrono_literals;
using namespace zerometal;
using cli::ClockReading;
using cli::MachineMonitor;

ClockReading reading(std::chrono::microseconds steady, std::chrono::microseconds system) {
  return {.steady = TimePoint{} + steady, .system = LogTime{1436509052s} + system};
}

TEST(MachineMonitor, IsSilentWhileBothClocksAdvanceAlike) {
  MachineMonitor monitor{reading(0ms, 0ms)};
  EXPECT_TRUE(monitor.step(reading(10ms, 11ms), 10ms).empty());
  // 50 ms too late is still accepted, and so is a gradual correction, however much it adds up to.
  EXPECT_TRUE(monitor.step(reading(70ms, 73ms), 10ms).empty());
  EXPECT_TRUE(monitor.step(reading(80ms, 86ms), 10ms).empty());
}

TEST(MachineMonitor, ReportsAStall) {
  MachineMonitor monitor{reading(0ms, 0ms)};
  const auto events = monitor.step(reading(61ms, 61ms), 10ms);
  ASSERT_EQ(events.size(), 1U);
  EXPECT_EQ(std::get<cli::MachineStalled>(events.front().content).duration, 51ms);
  EXPECT_TRUE(monitor.step(reading(71ms, 71ms), 10ms).empty());
}

TEST(MachineMonitor, ReportsAClockThatIsSet) {
  MachineMonitor monitor{reading(0ms, 0ms)};
  auto events = monitor.step(reading(10ms, -110ms), 10ms);
  ASSERT_EQ(events.size(), 1U);
  EXPECT_EQ(std::get<cli::ClockChanged>(events.front().content).change, -120ms);
  EXPECT_TRUE(monitor.step(reading(20ms, -100ms), 10ms).empty());
  events = monitor.step(reading(30ms, -86ms), 10ms);
  ASSERT_EQ(events.size(), 1U);
  EXPECT_EQ(std::get<cli::ClockChanged>(events.front().content).change, 4ms);
}

TEST(MachineMonitor, FindsAChangeAfterAReadingThatWasInterrupted) {
  MachineMonitor monitor{reading(0ms, 0ms)};
  EXPECT_TRUE(monitor.step({.steady = TimePoint{} + 10ms, .system = {}}, 10ms).empty());
  const auto events = monitor.step(reading(20ms, 120ms), 10ms);
  ASSERT_EQ(events.size(), 1U);
  EXPECT_EQ(std::get<cli::ClockChanged>(events.front().content).change, 100ms);
}

}  // namespace
