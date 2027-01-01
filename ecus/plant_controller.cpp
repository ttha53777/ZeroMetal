#include "plant_controller.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

#include "driving.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal::ecus {
namespace {

/// How hard the driver has to press the accelerator, from 0 to full_demand.
std::int32_t motor_demand(const VehicleModel& vehicle) {
  constexpr double force_per_speed_error = 3000;  // N per m/s
  const double force = vehicle.resistance() + (force_per_speed_error * (cruising_speed - vehicle.speed()));
  return static_cast<std::int32_t>(std::lround(std::clamp(force / max_motor_force, 0.0, 1.0) * full_demand));
}

/// Converts to millimetres, which are sent as 16 or 32 bits without a sign.
template <typename Number>
Number to_millimetres(double metres) {
  constexpr double millimetres_per_metre = 1000;
  return static_cast<Number>(std::min(std::round(metres * millimetres_per_metre),
                                      static_cast<double>(std::numeric_limits<Number>::max())));
}

}  // namespace

PlantController::PlantController(std::span<const EcuId> /*monitored*/, SafetyTimeouts timeouts,
                                 TimePoint start)
    : observed_time_{start, timeouts.max_step}, start_{start}, last_cycle_{start}, vehicle_{cruising_speed} {}

void PlantController::on_frame(const CanFrame& frame, TimePoint now) {
  if (const auto command = decode_actuator_command(frame)) {
    vehicle_.command(command->ecu, command->force);
    last_commands_[command->ecu] = observed_time_.advance(now);
  }
}

EcuState PlantController::on_cycle(TimePoint now, Transport& transport) {
  release_silent_actuators(observed_time_.advance(now));
  vehicle_.advance(now - last_cycle_);
  last_cycle_ = now;

  const bool braking = now - start_ >= braking_time;
  const std::int32_t brake = braking ? full_demand : 0;
  const std::int32_t motor = braking ? 0 : motor_demand(vehicle_);
  // If the network is congested these are lost; the next cycle sends newer ones.
  static_cast<void>(
      transport.send(encode(VehicleMotion{.speed = to_millimetres<std::uint16_t>(vehicle_.speed()),
                                          .brake_demand = static_cast<std::uint16_t>(brake),
                                          .distance = to_millimetres<std::uint32_t>(vehicle_.distance())})));
  static_cast<void>(transport.send(
      encode(SensorValue{.sensor = brake_demand_sensor, .value = brake, .counter = counter_})));
  static_cast<void>(transport.send(
      encode(SensorValue{.sensor = motor_demand_sensor, .value = motor, .counter = counter_})));
  ++counter_;
  return EcuState::operational;
}

void PlantController::release_silent_actuators(TimePoint observed_now) {
  constexpr std::chrono::milliseconds timeout{100};
  for (const auto& [ecu, time] : last_commands_) {
    if (observed_now - time >= timeout) {
      vehicle_.command(ecu, 0);
    }
  }
}

}  // namespace zerometal::ecus
