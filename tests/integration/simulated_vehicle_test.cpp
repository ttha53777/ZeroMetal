// Runs the three bundled controllers in one process on a simulated clock and in-memory bus.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "actuator_controller.hpp"
#include "safety_controller.hpp"
#include "vehicle.hpp"
#include "zerometal/ecu.hpp"
#include "zerometal/faulty_transport.hpp"
#include "zerometal/in_memory_transport.hpp"
#include "zerometal/simulated_clock.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

class Node {
 public:
  Node(InMemoryBus& bus, EcuId id, std::unique_ptr<Controller> controller)
      : bus_transport_{bus, 64}, controller_{std::move(controller)}, ecu_{id, *controller_, transport_, 2} {}

  void run_cycle(TimePoint now) {
    if (running_ && now >= busy_until_) {
      busy_until_ = now + cycle_time_;
      static_cast<void>(transport_.advance(now));  // The simulated bus is never congested.
      ecu_.run_cycle(now);
    }
  }
  /// Makes every cycle from now on take this long, instead of finishing before the next is due.
  void slow_down(Duration cycle_time) { cycle_time_ = cycle_time; }
  void stop() { running_ = false; }
  void inject(const Fault& fault) { transport_.inject(fault); }
  [[nodiscard]] EcuState state() const { return ecu_.state(); }

 private:
  InMemoryTransport bus_transport_;
  FaultyTransport transport_{bus_transport_, 1};
  std::unique_ptr<Controller> controller_;
  Ecu ecu_;
  bool running_ = true;
  Duration cycle_time_{};
  TimePoint busy_until_;
};

class Vehicle {
 public:
  void run_for(Duration duration) {
    const auto end = clock_.now() + duration;
    while (clock_.now() < end) {
      safety_.run_cycle(clock_.now());
      braking_.run_cycle(clock_.now());
      propulsion_.run_cycle(clock_.now());
      while (const auto frame = observer_.receive()) {
        trace_.emplace_back(clock_.now(), *frame);
      }
      clock_.advance(10ms);
    }
  }

  /// Time passes, but no ECU runs.
  void pause_for(Duration duration) { clock_.advance(duration); }

  /// The first safe-state request on the bus and when it was sent.
  [[nodiscard]] std::optional<std::pair<TimePoint, SafeStateRequest>> first_request() const {
    for (const auto& [time, frame] : trace_) {
      if (const auto request = decode_safe_state_request(frame)) {
        return std::pair{time, *request};
      }
    }
    return std::nullopt;
  }

  [[nodiscard]] TimePoint now() const { return clock_.now(); }
  [[nodiscard]] const auto& trace() const { return trace_; }
  Node& safety() { return safety_; }
  Node& braking() { return braking_; }
  Node& propulsion() { return propulsion_; }

 private:
  static std::unique_ptr<Controller> make_actuator() {
    return std::make_unique<ecus::ActuatorController>(std::array{EcuId::safety}, ecus::safety_timeouts,
                                                      TimePoint{});
  }

  SimulatedClock clock_;
  InMemoryBus bus_;
  InMemoryTransport observer_{bus_, 64};
  Node safety_{
      bus_, EcuId::safety,
      std::make_unique<ecus::SafetyController>(ecus::monitored_ecus, ecus::safety_timeouts, TimePoint{})};
  Node braking_{bus_, EcuId::braking, make_actuator()};
  Node propulsion_{bus_, EcuId::propulsion, make_actuator()};
  std::vector<std::pair<TimePoint, CanFrame>> trace_;
};

TEST(SimulatedVehicle, StaysOperationalWithoutFaults) {
  Vehicle vehicle;
  vehicle.run_for(60s);

  EXPECT_EQ(vehicle.first_request(), std::nullopt);
  EXPECT_EQ(vehicle.safety().state(), EcuState::operational);
  EXPECT_EQ(vehicle.braking().state(), EcuState::operational);
  EXPECT_EQ(vehicle.propulsion().state(), EcuState::operational);
}

TEST(SimulatedVehicle, LosingBrakingLeadsToSafeState) {
  Vehicle vehicle;
  vehicle.run_for(1s);
  vehicle.braking().stop();
  const auto stopped_at = vehicle.now();
  vehicle.run_for(200ms);

  const auto request = vehicle.first_request();
  ASSERT_TRUE(request.has_value());
  EXPECT_EQ(request->second,
            (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}));
  EXPECT_LE(request->first - stopped_at, 70ms);
  EXPECT_EQ(vehicle.safety().state(), EcuState::safe_state);
  EXPECT_EQ(vehicle.propulsion().state(), EcuState::safe_state);
}

TEST(SimulatedVehicle, StaysOperationalWhenTheMachinePauses) {
  Vehicle vehicle;
  for (const auto pause : {70ms, 270ms, 5000ms}) {
    vehicle.run_for(1s);
    vehicle.pause_for(pause);
  }
  vehicle.run_for(1s);

  EXPECT_EQ(vehicle.first_request(), std::nullopt);
  EXPECT_EQ(vehicle.safety().state(), EcuState::operational);
  EXPECT_EQ(vehicle.braking().state(), EcuState::operational);
  EXPECT_EQ(vehicle.propulsion().state(), EcuState::operational);
}

TEST(SimulatedVehicle, DetectsEcuLostDuringPause) {
  Vehicle vehicle;
  vehicle.run_for(1s);
  vehicle.braking().stop();
  vehicle.pause_for(270ms);
  const auto resumed_at = vehicle.now();
  vehicle.run_for(200ms);

  const auto request = vehicle.first_request();
  ASSERT_TRUE(request.has_value());
  EXPECT_EQ(request->second.ecu, EcuId::braking);
  EXPECT_LE(request->first - resumed_at, 60ms);
}

TEST(SimulatedVehicle, LosingSafetyEcuPutsTheOthersInSafeState) {
  Vehicle vehicle;
  vehicle.run_for(1s);
  vehicle.safety().stop();
  vehicle.run_for(200ms);

  EXPECT_EQ(vehicle.first_request(), std::nullopt);
  EXPECT_EQ(vehicle.braking().state(), EcuState::safe_state);
  EXPECT_EQ(vehicle.propulsion().state(), EcuState::safe_state);
}

TEST(SimulatedVehicle, MutingBrakingLeadsToSafeStateEverywhere) {
  Vehicle vehicle;
  vehicle.run_for(1s);
  vehicle.braking().inject({.kind = FaultKind::mute, .time = {}});
  vehicle.run_for(200ms);

  const auto request = vehicle.first_request();
  ASSERT_TRUE(request.has_value());
  EXPECT_EQ(request->second,
            (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}));
  // A muted ECU still hears the request.
  EXPECT_EQ(vehicle.braking().state(), EcuState::safe_state);
  EXPECT_EQ(vehicle.propulsion().state(), EcuState::safe_state);
}

TEST(SimulatedVehicle, MalformedHeartbeatsCountAsSilence) {
  Vehicle vehicle;
  vehicle.run_for(1s);
  vehicle.braking().inject({.kind = FaultKind::malform, .time = {}, .percent = 100});
  vehicle.run_for(200ms);

  const auto request = vehicle.first_request();
  ASSERT_TRUE(request.has_value());
  EXPECT_EQ(request->second.ecu, EcuId::braking);
}

TEST(SimulatedVehicle, OnlyTheOnsetOfADelayIsNoticed) {
  // The first delayed heartbeat comes one period plus the delay after the last normal one.
  const auto request_after_delay = [](Duration delay) {
    Vehicle vehicle;
    vehicle.run_for(1s);
    vehicle.braking().inject({.kind = FaultKind::delay, .time = {}, .delay = delay});
    vehicle.run_for(10s);
    return vehicle.first_request();
  };

  EXPECT_EQ(request_after_delay(30ms), std::nullopt);
  const auto request = request_after_delay(40ms);
  ASSERT_TRUE(request.has_value());
  EXPECT_EQ(request->second.ecu, EcuId::braking);
}

TEST(SimulatedVehicle, MissedDeadlinesAreNoticedOnlyIfHeartbeatsBecomeTooRare) {
  // One heartbeat every two cycles, so a gap of twice the cycle time.
  const auto request_with_cycles_of = [](Duration cycle_time) {
    Vehicle vehicle;
    vehicle.run_for(1s);
    vehicle.braking().slow_down(cycle_time);
    vehicle.run_for(10s);
    return vehicle.first_request();
  };

  EXPECT_EQ(request_with_cycles_of(20ms), std::nullopt);
  const auto request = request_with_cycles_of(40ms);
  ASSERT_TRUE(request.has_value());
  EXPECT_EQ(request->second.ecu, EcuId::braking);
}

TEST(SimulatedVehicle, SlowEcuIsSlowToNoticeTheLossOfThePeerItWatches) {
  Vehicle vehicle;
  vehicle.run_for(1s);
  vehicle.braking().slow_down(50ms);
  vehicle.safety().stop();

  // Each cycle counts for at most 15 ms towards the timeout of 60 ms, so it takes four.
  vehicle.run_for(120ms);
  EXPECT_EQ(vehicle.propulsion().state(), EcuState::safe_state);
  EXPECT_EQ(vehicle.braking().state(), EcuState::operational);
  vehicle.run_for(180ms);
  EXPECT_EQ(vehicle.braking().state(), EcuState::safe_state);
}

TEST(SimulatedVehicle, EcuMissingAtStartupLeadsToSafeState) {
  Vehicle vehicle;
  vehicle.propulsion().stop();
  vehicle.run_for(600ms);

  const auto request = vehicle.first_request();
  ASSERT_TRUE(request.has_value());
  EXPECT_EQ(request->first, TimePoint{500ms});
  EXPECT_EQ(request->second,
            (SafeStateRequest{.kind = SafetyFaultKind::startup_timeout, .ecu = EcuId::propulsion}));
  EXPECT_EQ(vehicle.braking().state(), EcuState::safe_state);
}

TEST(SimulatedVehicle, RepeatsExactlyFromTheSameInputs) {
  const auto run_scenario = [] {
    Vehicle vehicle;
    vehicle.run_for(300ms);
    vehicle.propulsion().stop();
    vehicle.run_for(300ms);
    return vehicle.trace();
  };

  EXPECT_EQ(run_scenario(), run_scenario());
}

}  // namespace
