#include "vehicle_model.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace zerometal::ecus {
namespace {

constexpr double mass = 1500;                 // kg
constexpr double rolling_resistance = 220;    // N, about 1.5 % of the weight.
constexpr double air_resistance = 0.4;        // N per (m/s)^2
constexpr double brake_time_constant = 0.05;  // s
constexpr double motor_time_constant = 0.1;   // s

}  // namespace

void VehicleModel::advance(Duration duration) {
  // Short compared with the time constants.
  constexpr Duration max_step = std::chrono::milliseconds{1};
  while (duration > Duration::zero()) {
    const auto current = std::min(duration, max_step);
    step(std::chrono::duration<double>{current}.count());
    duration -= current;
  }
}

double VehicleModel::resistance() const noexcept {
  return rolling_resistance + (air_resistance * speed_ * speed_);
}

void VehicleModel::step(double seconds) {
  double driving = 0;
  double slowing = resistance();
  for (auto& [ecu, actuator] : actuators_) {
    const double time_constant =
        actuator.commanded < 0 || actuator.applied < 0 ? brake_time_constant : motor_time_constant;
    actuator.applied += (actuator.commanded - actuator.applied) * seconds / time_constant;
    (actuator.applied < 0 ? slowing : driving) += std::abs(actuator.applied);
  }
  const double before = speed_;
  speed_ = std::max(0.0, speed_ + ((driving - slowing) / mass * seconds));
  distance_ += (before + speed_) / 2 * seconds;
}

}  // namespace zerometal::ecus
