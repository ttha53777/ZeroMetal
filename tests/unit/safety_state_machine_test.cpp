#include "zerometal/safety_state_machine.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <optional>
#include <span>
#include <stdexcept>

#include "zerometal/simulated_clock.hpp"

namespace {

using namespace std::chrono_literals;
using zerometal::EcuId;
using zerometal::SafetyFault;
using zerometal::SafetyFaultKind;
using zerometal::SafetyState;
using zerometal::SafetyStateMachine;
using zerometal::SafetyTimeouts;
using zerometal::SimulatedClock;
using zerometal::TimePoint;

constexpr std::array monitored{EcuId::braking, EcuId::propulsion};
constexpr SafetyTimeouts timeouts{.startup = 500ms, .heartbeat = 60ms};

SafetyStateMachine make_machine(TimePoint start) { return {monitored, timeouts, start}; }

SafetyStateMachine make_nominal_machine(TimePoint start) {
  auto machine = make_machine(start);
  machine.on_heartbeat(EcuId::braking, start);
  machine.on_heartbeat(EcuId::propulsion, start);
  return machine;
}

TEST(SafetyStateMachine, StartsInInitWithoutFault) {
  const auto machine = make_machine(TimePoint{});

  EXPECT_EQ(machine.state(), SafetyState::init);
  EXPECT_EQ(machine.fault(), std::nullopt);
}

TEST(SafetyStateMachine, BecomesNominalOnceEveryEcuIsHeard) {
  auto machine = make_machine(TimePoint{});

  EXPECT_EQ(machine.on_heartbeat(EcuId::braking, TimePoint{1ms}), SafetyState::init);
  EXPECT_EQ(machine.on_heartbeat(EcuId::braking, TimePoint{2ms}), SafetyState::init);
  EXPECT_EQ(machine.on_heartbeat(EcuId::propulsion, TimePoint{3ms}), SafetyState::nominal);
  EXPECT_EQ(machine.fault(), std::nullopt);
}

TEST(SafetyStateMachine, StartupTimeoutExpiresExactlyAtLimitFromStart) {
  const TimePoint start{7s};
  auto machine = make_machine(start);
  machine.on_heartbeat(EcuId::braking, start + 1ms);

  EXPECT_EQ(machine.update(start + 500ms - 1ns), SafetyState::init);
  EXPECT_EQ(machine.update(start + 500ms), SafetyState::safe_state_requested);
  EXPECT_EQ(machine.fault(), (SafetyFault{.kind = SafetyFaultKind::startup_timeout,
                                          .ecu = EcuId::propulsion,
                                          .detected_at = start + 500ms}));
}

TEST(SafetyStateMachine, HeartbeatAtStartupLimitIsTooLate) {
  auto machine = make_machine(TimePoint{});
  machine.on_heartbeat(EcuId::braking, TimePoint{499ms});

  EXPECT_EQ(machine.on_heartbeat(EcuId::propulsion, TimePoint{500ms}), SafetyState::safe_state_requested);
}

TEST(SafetyStateMachine, EcuSilentDuringStartupMustBeHeardAgain) {
  auto machine = make_machine(TimePoint{});
  machine.on_heartbeat(EcuId::braking, TimePoint{});

  EXPECT_EQ(machine.on_heartbeat(EcuId::propulsion, TimePoint{60ms}), SafetyState::init);
  EXPECT_EQ(machine.on_heartbeat(EcuId::braking, TimePoint{70ms}), SafetyState::nominal);
}

TEST(SafetyStateMachine, HeartbeatTimeoutExpiresExactlyAtLimit) {
  auto machine = make_nominal_machine(TimePoint{});
  machine.on_heartbeat(EcuId::propulsion, TimePoint{20ms});

  EXPECT_EQ(machine.update(TimePoint{60ms - 1ns}), SafetyState::nominal);
  EXPECT_EQ(machine.update(TimePoint{60ms}), SafetyState::safe_state_requested);
  EXPECT_EQ(machine.fault(), (SafetyFault{.kind = SafetyFaultKind::heartbeat_timeout,
                                          .ecu = EcuId::braking,
                                          .detected_at = TimePoint{60ms}}));
}

TEST(SafetyStateMachine, LateHeartbeatDoesNotHideGap) {
  auto machine = make_nominal_machine(TimePoint{});
  machine.on_heartbeat(EcuId::propulsion, TimePoint{50ms});

  // No update() ran between the expiry and the late heartbeat.
  EXPECT_EQ(machine.on_heartbeat(EcuId::braking, TimePoint{65ms}), SafetyState::safe_state_requested);
}

TEST(SafetyStateMachine, ReportsEcuSilentTheLongest) {
  auto machine = make_nominal_machine(TimePoint{});
  machine.on_heartbeat(EcuId::braking, TimePoint{20ms});
  machine.on_heartbeat(EcuId::propulsion, TimePoint{20ms + 1ns});

  machine.update(TimePoint{1s});

  ASSERT_TRUE(machine.fault().has_value());
  EXPECT_EQ(machine.fault()->ecu, EcuId::braking);
}

TEST(SafetyStateMachine, RequestIsLatchedAndKeepsFirstFault) {
  auto machine = make_nominal_machine(TimePoint{});
  machine.update(TimePoint{60ms});
  const auto first = machine.fault();

  machine.on_heartbeat(EcuId::braking, TimePoint{70ms});
  machine.on_heartbeat(EcuId::propulsion, TimePoint{70ms});
  machine.update(TimePoint{10s});

  EXPECT_EQ(machine.state(), SafetyState::safe_state_requested);
  EXPECT_EQ(machine.fault(), first);
}

TEST(SafetyStateMachine, IgnoresUnmonitoredEcu) {
  auto machine = make_machine(TimePoint{});
  machine.on_heartbeat(EcuId::braking, TimePoint{});

  EXPECT_EQ(machine.on_heartbeat(EcuId::safety, TimePoint{}), SafetyState::init);
}

TEST(SafetyStateMachine, StaysNominalWithPeriodicHeartbeatsUntilOneStops) {
  SimulatedClock clock;
  auto machine = make_nominal_machine(clock.now());

  // 30 simulated seconds of 20 ms heartbeats.
  for (int cycle = 0; cycle < 1500; ++cycle) {
    clock.advance(20ms);
    machine.on_heartbeat(EcuId::braking, clock.now());
    machine.on_heartbeat(EcuId::propulsion, clock.now());
  }
  ASSERT_EQ(machine.state(), SafetyState::nominal);

  const auto last_braking_heartbeat = clock.now();
  while (machine.state() == SafetyState::nominal && clock.now() < last_braking_heartbeat + 1s) {
    clock.advance(10ms);
    machine.on_heartbeat(EcuId::propulsion, clock.now());
  }

  EXPECT_EQ(machine.fault(), (SafetyFault{.kind = SafetyFaultKind::heartbeat_timeout,
                                          .ecu = EcuId::braking,
                                          .detected_at = last_braking_heartbeat + 60ms}));
}

TEST(SafetyStateMachine, PauseOfTheCallerCountsForAtMostOneStep) {
  SafetyStateMachine machine{monitored, {.startup = 500ms, .heartbeat = 60ms, .max_step = 15ms}, TimePoint{}};
  // One pause during startup and one while nominal, each longer than every timeout.
  machine.on_heartbeat(EcuId::braking, TimePoint{10s});
  EXPECT_EQ(machine.on_heartbeat(EcuId::propulsion, TimePoint{10s}), SafetyState::nominal);
  EXPECT_EQ(machine.update(TimePoint{20s}), SafetyState::nominal);

  // 15 ms have counted so far, so 45 ms remain.
  for (const auto elapsed : {10ms, 20ms, 30ms, 40ms}) {
    EXPECT_EQ(machine.update(TimePoint{20s + elapsed}), SafetyState::nominal);
  }
  EXPECT_EQ(machine.update(TimePoint{20s + 45ms}), SafetyState::safe_state_requested);
  ASSERT_TRUE(machine.fault().has_value());
  EXPECT_EQ(machine.fault()->detected_at, TimePoint{20s + 45ms});
}

TEST(SafetyStateMachine, RepeatedPausesDoNotPreventDetection) {
  SafetyStateMachine machine{monitored, {.startup = 500ms, .heartbeat = 60ms, .max_step = 15ms}, TimePoint{}};
  machine.on_heartbeat(EcuId::braking, TimePoint{});
  machine.on_heartbeat(EcuId::propulsion, TimePoint{});

  EXPECT_EQ(machine.update(TimePoint{1s}), SafetyState::nominal);
  EXPECT_EQ(machine.update(TimePoint{2s}), SafetyState::nominal);
  EXPECT_EQ(machine.update(TimePoint{3s}), SafetyState::nominal);
  EXPECT_EQ(machine.update(TimePoint{4s}), SafetyState::safe_state_requested);
}

TEST(SafetyStateMachine, RejectsInvalidConfiguration) {
  constexpr std::array duplicates{EcuId::braking, EcuId::braking};
  const auto construct = [](std::span<const EcuId> ecus, SafetyTimeouts limits) {
    const SafetyStateMachine machine{ecus, limits, TimePoint{}};
  };

  EXPECT_THROW(construct({}, timeouts), std::invalid_argument);
  EXPECT_THROW(construct(duplicates, timeouts), std::invalid_argument);
  EXPECT_THROW(construct(monitored, {.startup = 0ms, .heartbeat = 60ms}), std::invalid_argument);
  EXPECT_THROW(construct(monitored, {.startup = 500ms, .heartbeat = -1ms}), std::invalid_argument);
  EXPECT_THROW(construct(monitored, {.startup = 500ms, .heartbeat = 60ms, .max_step = 0ms}),
               std::invalid_argument);
}

}  // namespace
