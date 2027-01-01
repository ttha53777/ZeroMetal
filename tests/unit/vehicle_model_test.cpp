#include "vehicle_model.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>

namespace {

using namespace std::chrono_literals;
using zerometal::Duration;
using zerometal::EcuId;
using zerometal::ecus::VehicleModel;

/// Returns the distance from now until the vehicle stands.
double stop(VehicleModel& vehicle) {
  const double before = vehicle.distance();
  for (int i = 0; i < 1000 && vehicle.speed() > 0; ++i) {
    vehicle.advance(10ms);
  }
  EXPECT_EQ(vehicle.speed(), 0);
  return vehicle.distance() - before;
}

TEST(VehicleModel, StopsInTheDistanceThatPhysicsPredicts) {
  VehicleModel vehicle{14};
  vehicle.command(EcuId{2}, -6000);
  vehicle.command(EcuId{3}, -6000);
  // v^2 / 2a with a = F / m, and the distance covered while the brakes build up. Resistance takes off a
  // little.
  const double expected = (14.0 * 14.0 / (2 * 8.0)) + (14.0 * 0.05);
  EXPECT_NEAR(stop(vehicle), expected, 0.4);
}

TEST(VehicleModel, HalfTheBrakesNeedAboutTwiceTheDistance) {
  VehicleModel both{14};
  both.command(EcuId{2}, -6000);
  both.command(EcuId{3}, -6000);
  VehicleModel one{14};
  one.command(EcuId{2}, -6000);
  EXPECT_NEAR(stop(one) / stop(both), 1.9, 0.1);
}

TEST(VehicleModel, KeepsItsSpeedIfTheForceEqualsTheResistance) {
  VehicleModel vehicle{14};
  // Once the motor has reached its force.
  vehicle.command(EcuId{4}, static_cast<std::int32_t>(vehicle.resistance()));
  vehicle.advance(1s);
  const double speed = vehicle.speed();
  vehicle.advance(10s);
  EXPECT_NEAR(vehicle.speed(), speed, 0.05);
}

TEST(VehicleModel, AcceleratesAndRollsToAStop) {
  VehicleModel vehicle{0};
  vehicle.command(EcuId{4}, 4500);
  vehicle.advance(2s);
  // Newton's law, less the resistance and the time in which the motor builds up its force.
  EXPECT_NEAR(vehicle.speed(), 2 * (4500.0 - 230) / 1500, 0.4);
  vehicle.command(EcuId{4}, 0);
  vehicle.advance(60s);
  EXPECT_EQ(vehicle.speed(), 0);
}

TEST(VehicleModel, BrakesDoNotMoveAStandingVehicle) {
  VehicleModel vehicle{0};
  vehicle.command(EcuId{2}, -6000);
  vehicle.advance(5s);
  EXPECT_EQ(vehicle.speed(), 0);
  EXPECT_EQ(vehicle.distance(), 0);
}

TEST(VehicleModel, DoesNotDependOnHowTimeIsDivided) {
  const auto distance_in_steps_of = [](Duration step) {
    VehicleModel vehicle{14};
    vehicle.command(EcuId{2}, -6000);
    for (Duration time{}; time < 2s; time += step) {
      vehicle.advance(step);
    }
    return vehicle.distance();
  };
  EXPECT_NEAR(distance_in_steps_of(10ms), distance_in_steps_of(2s), 1e-6);
  EXPECT_NEAR(distance_in_steps_of(10ms), distance_in_steps_of(12500us), 1e-2);
}

}  // namespace
