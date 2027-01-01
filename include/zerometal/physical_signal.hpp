#pragma once

#include <cstdint>

#include "zerometal/can_frame.hpp"

namespace zerometal {

/// Frames with identifiers from here on stand for the physical world: forces and motion, which a real vehicle
/// does not send over its network. They share the bus so that they are recorded with everything else, but
/// faults of the network do not affect them.
inline constexpr std::uint32_t first_physical_signal_id = 0x700;

[[nodiscard]] inline bool is_physical_signal(const CanFrame& frame) noexcept {
  return frame.id() >= first_physical_signal_id;
}

}  // namespace zerometal
