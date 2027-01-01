#include "actuator_controller.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>

#include "vehicle.hpp"
#include "zerometal/in_memory_transport.hpp"
#include "zerometal/protocol.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

class ActuatorControllerTest : public ::testing::Test {
 protected:
  explicit ActuatorControllerTest(const ecus::ActuatorSpec& actuator = ecus::brake)
      : controller_{EcuId{7}, actuator, std::array{EcuId::safety}, ecus::safety_timeouts, now_} {}

  /// Runs a cycle with a heartbeat of the safety ECU and, if given, a demand. Returns the force commanded.
  std::optional<std::int32_t> cycle(std::uint8_t sensor, std::optional<std::int32_t> demand) {
    now_ += 10ms;
    controller_.on_frame(
        encode(Heartbeat{.sender = EcuId::safety, .state = EcuState::operational, .sequence = 0}), now_);
    if (demand) {
      controller_.on_frame(encode(SensorValue{.sensor = sensor, .value = *demand, .counter = counter_++}),
                           now_);
    }
    state_ = controller_.on_cycle(now_, transport_);
    const auto frame = bus_end_.receive();
    const auto command = frame ? decode_actuator_command(*frame) : std::nullopt;
    if (!command) {
      return std::nullopt;
    }
    EXPECT_EQ(command->ecu, EcuId{7});
    return command->force;
  }
  std::optional<std::int32_t> brake(std::optional<std::int32_t> demand) {
    return cycle(ecus::brake_demand_sensor, demand);
  }
  void request_safe_state() { controller_.on_frame(encode(SafeStateRequest{}), now_); }

  [[nodiscard]] EcuState state() const { return state_; }

 private:
  InMemoryBus bus_;
  InMemoryTransport transport_{bus_, 4};
  InMemoryTransport bus_end_{bus_, 4};
  TimePoint now_;
  ecus::ActuatorController controller_;
  std::uint8_t counter_ = 0;
  EcuState state_ = EcuState::starting;
};

class MotorControllerTest : public ActuatorControllerTest {
 protected:
  MotorControllerTest() : ActuatorControllerTest{ecus::motor} {}
};

TEST_F(ActuatorControllerTest, CommandsTheDemandedForce) {
  EXPECT_EQ(brake(0), 0);
  EXPECT_EQ(brake(250), -1500);
  EXPECT_EQ(brake(1000), -6000);
  EXPECT_EQ(state(), EcuState::operational);
}

TEST_F(ActuatorControllerTest, LimitsInvalidDemands) {
  EXPECT_EQ(brake(5000), -6000);
  EXPECT_EQ(brake(-5000), 0);
}

TEST_F(ActuatorControllerTest, CommandsNothingWithoutADemand) {
  for (int i = 0; i < 100; ++i) {
    EXPECT_EQ(brake(std::nullopt), std::nullopt);
  }
  EXPECT_EQ(cycle(ecus::motor_demand_sensor, 500), std::nullopt);
  EXPECT_EQ(state(), EcuState::operational);
}

TEST_F(ActuatorControllerTest, BrakesInTheSafeStateAndHarderOnDemand) {
  EXPECT_EQ(brake(0), 0);
  request_safe_state();
  EXPECT_EQ(brake(0), -3000);
  EXPECT_EQ(state(), EcuState::safe_state);
  EXPECT_EQ(brake(1000), -6000);
  EXPECT_EQ(brake(0), -3000);
}

TEST_F(ActuatorControllerTest, EntersTheSafeStateForGoodWhenTheDemandIsLost) {
  EXPECT_EQ(brake(100), -600);
  for (int i = 0; i < 11; ++i) {
    EXPECT_EQ(brake(std::nullopt), -600);
  }
  EXPECT_EQ(brake(std::nullopt), -3000);
  EXPECT_EQ(state(), EcuState::safe_state);
  EXPECT_EQ(brake(100), -3000);
}

TEST_F(MotorControllerTest, DoesNothingInTheSafeState) {
  EXPECT_EQ(cycle(ecus::motor_demand_sensor, 1000), 4500);
  request_safe_state();
  EXPECT_EQ(cycle(ecus::motor_demand_sensor, 1000), 0);
}

}  // namespace
