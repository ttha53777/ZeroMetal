#pragma once

#include <cstdint>

/// What the speed sensor and its receivers agree on. The value is in hundredths of a km/h and is sent in
/// every control cycle.
constexpr std::uint8_t speed_sensor_number = 1;
