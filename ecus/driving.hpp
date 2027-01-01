#pragma once

#include <chrono>
#include <cstdint>

#include "zerometal/clock.hpp"

namespace zerometal::ecus {

/// The demands of the driver, which the plant sends as a SensorValue in every cycle, from 0 to full_demand.
inline constexpr std::uint8_t brake_demand_sensor = 16;
inline constexpr std::uint8_t motor_demand_sensor = 17;
inline constexpr std::int32_t full_demand = 1000;

/// What one ECU can do, in newtons; forces that slow the vehicle down are negative. Plausible values for a
/// passenger car with two braking ECUs, not those of a particular one.
inline constexpr std::int32_t max_brake_force = -6000;
inline constexpr std::int32_t max_motor_force = 4500;

/// The driver holds this speed, in metres per second (50 km/h), and then brakes as hard as possible.
inline constexpr double cruising_speed = 50 / 3.6;
inline constexpr Duration braking_time = std::chrono::seconds{3};

}  // namespace zerometal::ecus
