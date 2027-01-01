// Runs configs/emergency-stop.json in one process on a simulated clock: the driver brakes at 3 s.

#include "driving.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "actuator_controller.hpp"
#include "plant_controller.hpp"
#include "safety_controller.hpp"
#include "simulated_node.hpp"
#include "vehicle.hpp"
#include "zerometal/in_memory_transport.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/simulated_clock.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;
using zerometal::testing::Node;

constexpr EcuId front{2};
constexpr EcuId rear{3};
constexpr EcuId motor{4};
constexpr EcuId plant{5};
constexpr std::array watched{front, rear, motor, plant};

class Drive {
 public:
  void run_until(Duration time) {
    while (clock_.now() < TimePoint{time}) {
      for (auto* const node : {&safety_, &front_, &rear_, &motor_, &plant_}) {
        node->run_cycle(clock_.now());
      }
      while (const auto frame = observer_.receive()) {
        if (const auto motion = decode_vehicle_motion(*frame)) {
          if (motion->brake_demand > 0 && !braked_at_) {
            braked_at_ = motion->distance;
          }
          motion_ = *motion;
        }
      }
      clock_.advance(10ms);
    }
  }

  /// In metres, or nullopt if the vehicle still moves or the driver has not braked.
  [[nodiscard]] std::optional<double> braking_distance() const {
    return motion_.speed == 0 && braked_at_ ? std::optional{(motion_.distance - *braked_at_) / 1000.0}
                                            : std::nullopt;
  }

  [[nodiscard]] const VehicleMotion& motion() const { return motion_; }
  Node& front_brakes() { return front_; }
  Node& rear_brakes() { return rear_; }
  Node& propulsion() { return motor_; }
  Node& driver() { return plant_; }

 private:
  static std::unique_ptr<Controller> make_actuator(EcuId id, const ecus::ActuatorSpec& actuator) {
    return std::make_unique<ecus::ActuatorController>(id, actuator, std::array{EcuId::safety},
                                                      ecus::safety_timeouts, TimePoint{});
  }

  SimulatedClock clock_;
  InMemoryBus bus_;
  InMemoryTransport observer_{bus_, 64};
  Node safety_{bus_, EcuId::safety,
               std::make_unique<ecus::SafetyController>(watched, ecus::safety_timeouts, TimePoint{})};
  Node front_{bus_, front, make_actuator(front, ecus::brake)};
  Node rear_{bus_, rear, make_actuator(rear, ecus::brake)};
  Node motor_{bus_, motor, make_actuator(motor, ecus::motor)};
  Node plant_{
      bus_, plant,
      std::make_unique<ecus::PlantController>(std::array{EcuId::safety}, ecus::safety_timeouts, TimePoint{})};
  VehicleMotion motion_{};
  std::optional<std::uint32_t> braked_at_;
};

double braking_distance_with(const std::function<void(Drive&)>& inject, Duration time) {
  Drive drive;
  drive.run_until(time);
  inject(drive);
  drive.run_until(15s);
  const auto distance = drive.braking_distance();
  EXPECT_TRUE(distance.has_value());
  return distance.value_or(0);
}

double normal_braking_distance() {
  return braking_distance_with([](Drive&) {}, 0s);
}

TEST(Driving, TheDriverHoldsTheSpeedAndStops) {
  Drive drive;
  drive.run_until(3s);
  EXPECT_NEAR(drive.motion().speed / 1000.0, ecus::cruising_speed, 0.05);
  EXPECT_NEAR(drive.motion().distance / 1000.0, 3 * ecus::cruising_speed, 0.3);
  drive.run_until(8s);
  EXPECT_EQ(drive.motion().speed, 0);
  // v^2 / 2a is 12.1 m at 8 m/s^2; build-up of the brakes and communication add to it.
  EXPECT_NEAR(drive.braking_distance().value_or(0), 12.9, 0.6);
}

TEST(Driving, LosingTheRearBrakesWhileBrakingAlmostDoublesTheDistance) {
  const auto distance = braking_distance_with([](Drive& drive) { drive.rear_brakes().stop(); }, 3s);
  EXPECT_GT(distance, 1.6 * normal_braking_distance());
  EXPECT_LT(distance, 2.0 * normal_braking_distance());
}

TEST(Driving, LosingAnyEcuBeforeBrakingStopsTheVehicle) {
  for (const auto member : {&Drive::front_brakes, &Drive::rear_brakes, &Drive::propulsion}) {
    Drive drive;
    drive.run_until(500ms);
    (drive.*member)().stop();
    drive.run_until(2990ms);
    EXPECT_LT(drive.motion().speed, 10000);  // The driver has not braked yet.
    EXPECT_EQ(drive.motion().brake_demand, 0);
    drive.run_until(10s);
    EXPECT_EQ(drive.motion().speed, 0);
  }
}

TEST(Driving, AMutedBrakeStillBrakes) {
  const auto distance = braking_distance_with(
      [](Drive& drive) { drive.rear_brakes().inject({.kind = FaultKind::mute, .time = {}}); }, 3s);
  EXPECT_NEAR(distance, normal_braking_distance(), 0.01);
}

TEST(Driving, ALateDemandCostsTheDistanceCoveredMeanwhile) {
  const auto distance = braking_distance_with(
      [](Drive& drive) { drive.driver().inject({.kind = FaultKind::delay, .time = {}, .delay = 30ms}); }, 1s);
  EXPECT_NEAR(distance - normal_braking_distance(), 0.03 * ecus::cruising_speed, 0.1);
}

}  // namespace
