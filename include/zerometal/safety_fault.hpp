#pragma once

#include <cstdint>

namespace zerometal {

enum class SafetyFaultKind : std::uint8_t { startup_timeout = 0, heartbeat_timeout = 1 };

}  // namespace zerometal
