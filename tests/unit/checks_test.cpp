#include "checks.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "zerometal/can_log.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;
using cli::Check;
using cli::CheckKind;
using cli::CheckMonitor;
using cli::Event;
using cli::parse_check;

TEST(ParseCheck, AcceptsEveryKind) {
  EXPECT_EQ(parse_check("safe-state-within=150ms"),
            (Check{.text = "safe-state-within=150ms", .kind = CheckKind::safe_state_within, .time = 150ms}));
  EXPECT_EQ(parse_check("stays-operational"),
            (Check{.text = "stays-operational", .kind = CheckKind::stays_operational}));
  const std::vector<std::pair<std::string, std::uint32_t>> distances{
      {"15m", 15000}, {"12.5m", 12500}, {"0.001m", 1}, {"1.05m", 1050}, {"999999.999m", 999999999}};
  for (const auto& [text, millimetres] : distances) {
    const auto check = parse_check("stops-within=" + text);
    ASSERT_TRUE(check) << text;
    EXPECT_EQ(check->kind, CheckKind::stops_within);
    EXPECT_EQ(check->distance, millimetres) << text;
  }
}

TEST(ParseCheck, AcceptsPatterns) {
  const auto within = parse_check("frame-within=081#3081@400ms");
  ASSERT_TRUE(within);
  EXPECT_EQ(within->kind, CheckKind::frame_within);
  EXPECT_EQ(within->time, 400ms);
  EXPECT_EQ(cli::format_pattern(within->pattern), "081#3081");
  const auto absent = parse_check("no-frame=7ff");
  ASSERT_TRUE(absent);
  EXPECT_EQ(absent->kind, CheckKind::no_frame);
  EXPECT_EQ(cli::format_pattern(absent->pattern), "7FF");
}

TEST(Matches, ComparesTheIdentifierAndTheFirstBytes) {
  const auto matches = [](std::string_view frame, std::string_view pattern) {
    return cli::matches(*parse_frame(frame), parse_check(std::string{"no-frame="}.append(pattern))->pattern);
  };
  EXPECT_TRUE(matches("081#3081111B", "081#3081"));
  EXPECT_TRUE(matches("081#3081", "081#3081"));
  EXPECT_TRUE(matches("081#3081", "081"));
  EXPECT_TRUE(matches("081#", "081"));
  EXPECT_FALSE(matches("081#30", "081#3081"));
  EXPECT_FALSE(matches("081#8130", "081#3081"));
  EXPECT_FALSE(matches("082#3081", "081#3081"));
  EXPECT_FALSE(matches("081#30", "081#3000"));  // The bytes that a frame lacks are not zero.
}

TEST(ParseCheck, RejectsEverythingElse) {
  for (const std::string_view text : {"",
                                      "=",
                                      "stops",
                                      "stops-within",
                                      "stops-within=",
                                      "stops-within=m",
                                      "stops-within=15",
                                      "stops-within=15 m",
                                      "stops-within=0m",
                                      "stops-within=0.000m",
                                      "stops-within=-1m",
                                      "stops-within=.5m",
                                      "stops-within=1.m",
                                      "stops-within=1.2345m",
                                      "stops-within=1.2.3m",
                                      "stops-within=1000000m",
                                      "stops-within=15km",
                                      "stops-within=15ms",
                                      "safe-state-within",
                                      "safe-state-within=",
                                      "safe-state-within=15m",
                                      "safe-state-within=0ms",
                                      "no-frame",
                                      "no-frame=",
                                      "no-frame=#",
                                      "no-frame=81",
                                      "no-frame=800",
                                      "no-frame=081#",
                                      "no-frame=081#3",
                                      "no-frame=081#R",
                                      "no-frame=081@1s",
                                      "no-frame=18FEF100",
                                      "frame-within=",
                                      "frame-within=@1s",
                                      "frame-within=081",
                                      "frame-within=081@",
                                      "frame-within=081@0ms",
                                      "frame-within=081#@1s",
                                      "stays-operational=",
                                      "stays-operational=1s",
                                      "Stays-operational"}) {
    EXPECT_EQ(parse_check(text), std::nullopt) << text;
  }
}

/// A vehicle with a safety ECU, a brake and a plant.
class CheckMonitorTest : public ::testing::Test {
 protected:
  static constexpr LogTime start{1436509052s};

  void observe(std::chrono::microseconds time, const std::string& ecu, decltype(Event::content) content) {
    monitor_.observe({.time = start + time, .ecu = ecu, .content = std::move(content)});
  }
  void all_operational() {
    for (const std::string ecu : {"safety", "brake", "plant"}) {
      observe(10ms, ecu, EcuState::starting);
      observe(50ms, ecu, EcuState::operational);
    }
  }
  /// The result of a check, such as "passed: every ECU did".
  [[nodiscard]] std::string result(std::string_view check) const {
    const auto [passed, inconclusive, detail] = monitor_.evaluate(*parse_check(check));
    const std::string failure = inconclusive ? "inconclusive: " : "failed: ";
    return (passed ? "passed: " : failure) + detail;
  }

 private:
  CheckMonitor monitor_{{.ecus = {{.name = "safety", .id = EcuId{1}, .controller = "safety", .program = ""},
                                  {.name = "brake", .id = EcuId{2}, .controller = "braking", .program = ""},
                                  {.name = "plant", .id = EcuId{3}, .controller = "plant", .program = ""}},
                         .timeouts = {}}};
};

constexpr Fault mute{.kind = FaultKind::mute, .time = 1s};
constexpr Fault crash{.kind = FaultKind::crash, .time = 1s};
constexpr ExitStatus killed{.signaled = true, .value = 9};

TEST_F(CheckMonitorTest, SafeStateIsTimedFromTheFirstFaultToTheLastEcu) {
  all_operational();
  // As reports can arrive.
  observe(1100ms, "brake", EcuState::safe_state);
  observe(1050ms, "safety", EcuState::safe_state);
  observe(1060ms, "brake", mute);
  observe(1s, "plant", mute);

  EXPECT_EQ(result("safe-state-within=100ms"),
            "passed: brake was the last to enter it, 100.000 ms after the first fault");
  EXPECT_EQ(result("safe-state-within=99ms"),
            "failed: brake was the last to enter it, 100.000 ms after the first fault");
}

TEST_F(CheckMonitorTest, SafeStateNeedsAFaultBeforeIt) {
  all_operational();
  observe(1s, "safety", EcuState::safe_state);
  observe(1s, "brake", EcuState::safe_state);
  EXPECT_EQ(result("safe-state-within=1s"), "failed: no fault was injected");

  observe(1100ms, "brake", mute);
  EXPECT_EQ(result("safe-state-within=1s"), "failed: safety entered it before the first fault");
}

TEST_F(CheckMonitorTest, SafeStateIsNotExpectedOfAnEcuThatCrashed) {
  all_operational();
  observe(1s, "brake", crash);
  observe(1010ms, "brake", killed);
  EXPECT_EQ(result("safe-state-within=100ms"), "failed: safety did not enter it");

  observe(1070ms, "safety", EcuState::safe_state);
  EXPECT_EQ(result("safe-state-within=100ms"),
            "passed: safety was the last to enter it, 70.000 ms after the first fault");
  // The crash counts, not the later moment at which its exit was noticed.
  EXPECT_EQ(result("safe-state-within=1ms"),
            "failed: safety was the last to enter it, 70.000 ms after the first fault");
}

TEST_F(CheckMonitorTest, SafeStateIsExpectedOfAnEcuThatEndsTooLate) {
  all_operational();
  observe(1s, "plant", mute);
  observe(1070ms, "safety", EcuState::safe_state);
  observe(1200ms, "brake", killed);
  EXPECT_EQ(result("safe-state-within=100ms"), "failed: brake did not enter it");
}

TEST_F(CheckMonitorTest, SafeStateNeedsAnEcu) {
  all_operational();
  observe(1s, "brake", crash);
  observe(1s, "brake", killed);
  observe(1s, "safety", killed);
  EXPECT_EQ(result("safe-state-within=100ms"), "failed: no ECU was left to enter it");
}

TEST_F(CheckMonitorTest, StopIsMeasuredFromWhenTheDriverBrakes) {
  EXPECT_EQ(result("stops-within=15m"), "failed: the vehicle did not stop");

  observe(4s, "", cli::VehicleStopped{.distance = 50000, .braking_distance = 15001});
  EXPECT_EQ(result("stops-within=15m"), "failed: the vehicle stopped 15.001 m after the driver braked");
  EXPECT_EQ(result("stops-within=15.001m"), "passed: the vehicle stopped 15.001 m after the driver braked");
}

TEST_F(CheckMonitorTest, StopBeforeTheDriverBrakesIsInTime) {
  observe(2s, "", cli::VehicleStopped{.distance = 20000, .braking_distance = {}});
  EXPECT_EQ(result("stops-within=15m"), "passed: the vehicle stopped before the driver braked");
}

cli::FrameMatched emergency(const std::string& pattern = "081#3081") {
  return {.pattern = *parse_frame(pattern), .frame = *parse_frame("081#3081111B")};
}

TEST_F(CheckMonitorTest, FrameIsTimedFromTheFirstFault) {
  const std::string check = "frame-within=081#3081@300ms";
  EXPECT_EQ(result(check), "failed: no fault was injected");
  // As reports can arrive.
  observe(1300ms, "", emergency());
  observe(1200ms, "brake", mute);
  observe(1s, "brake", mute);
  EXPECT_EQ(result(check), "passed: 081#3081111B appeared 300.000 ms after the first fault");
  EXPECT_EQ(result("frame-within=081#3081@299ms"),
            "failed: 081#3081111B appeared 300.000 ms after the first fault");
  EXPECT_EQ(result("frame-within=081@300ms"), "failed: no such frame appeared");
}

TEST_F(CheckMonitorTest, StallExcusesOnlyWhatFails) {
  observe(1s, "brake", mute);
  observe(1300ms, "", emergency());
  observe(2s, "", cli::MachineStalled{60ms});
  EXPECT_EQ(result("frame-within=081#3081@300ms"),
            "passed: 081#3081111B appeared 300.000 ms after the first fault");
  EXPECT_EQ(result("frame-within=081#3081@299ms"),
            "inconclusive: 081#3081111B appeared 300.000 ms after the first fault, but this machine stalled "
            "during the run");
}

TEST_F(CheckMonitorTest, NoTimeIsTrustedAfterTheClockWasSet) {
  observe(1s, "brake", mute);
  observe(1300ms, "", emergency());
  observe(1500ms, "", cli::ClockChanged{-120ms});
  EXPECT_EQ(result("frame-within=081#3081@1s"),
            "inconclusive: 081#3081111B appeared 300.000 ms after the first fault, but the clock of this "
            "machine was set during the run");
  // These do not depend on a time.
  EXPECT_EQ(result("no-frame=082"), "passed: no such frame appeared");
  EXPECT_EQ(result("no-frame=081#3081"), "failed: 081#3081111B appeared");
}

TEST_F(CheckMonitorTest, FrameMustNotAppearBeforeTheFault) {
  observe(999ms, "", emergency());
  observe(1s, "brake", mute);
  EXPECT_EQ(result("frame-within=081#3081@1s"), "failed: 081#3081111B appeared before the first fault");
}

TEST_F(CheckMonitorTest, FrameIsAbsentUnlessItMatches) {
  observe(1s, "", emergency());
  EXPECT_EQ(result("no-frame=082"), "passed: no such frame appeared");
  EXPECT_EQ(result("no-frame=081#3081"), "failed: 081#3081111B appeared");
}

TEST_F(CheckMonitorTest, FramesThatWereMissedLeaveNothingKnown) {
  observe(1s, "brake", mute);
  observe(1100ms, "", emergency());
  observe(1200ms, "", cli::FramesMissed{2});
  observe(1300ms, "", cli::FramesMissed{1});
  EXPECT_EQ(result("no-frame=082"), "failed: not known, as boot missed 3 frames on the bus");
  EXPECT_EQ(result("frame-within=081#3081@1s"), "failed: not known, as boot missed 3 frames on the bus");
}

TEST_F(CheckMonitorTest, StaysOperationalNeedsEveryEcu) {
  EXPECT_EQ(result("stays-operational"), "failed: safety did not become operational");
  all_operational();
  EXPECT_EQ(result("stays-operational"), "passed: every ECU did");
  observe(1s, "plant", killed);
  EXPECT_EQ(result("stays-operational"), "failed: plant ended");
  observe(1s, "brake", EcuState::safe_state);
  EXPECT_EQ(result("stays-operational"), "failed: brake entered its safe state");
}

}  // namespace
