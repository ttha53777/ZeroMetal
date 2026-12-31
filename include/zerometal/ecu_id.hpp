#pragma once

#include <cstdint>

namespace zerometal {

/// Identifies a controller on the network. Values other than the named ones are allowed.
enum class EcuId : std::uint8_t { safety = 1, braking = 2, propulsion = 3 };

}  // namespace zerometal
