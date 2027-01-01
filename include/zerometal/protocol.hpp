#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "zerometal/can_frame.hpp"
#include "zerometal/ecu_id.hpp"
#include "zerometal/safety_fault.hpp"

namespace zerometal {

enum class EcuState : std::uint8_t { starting = 0, operational = 1, safe_state = 2 };

[[nodiscard]] std::string_view to_string(EcuState state) noexcept;

/// Periodic proof that a controller is running. Sent with identifier 0x100 + sender.
struct Heartbeat {
  EcuId sender;  ///< Must not be zero.
  EcuState state;
  std::uint8_t sequence;  ///< Increases by one per heartbeat and wraps.

  friend bool operator==(const Heartbeat&, const Heartbeat&) = default;
};

/// Instruction from the safety ECU to every other ECU to enter its safe state. Identifier 0x010.
struct SafeStateRequest {
  SafetyFaultKind kind;
  EcuId ecu;  ///< The ECU at fault.

  friend bool operator==(const SafeStateRequest&, const SafeStateRequest&) = default;
};

[[nodiscard]] CanFrame encode(const Heartbeat& heartbeat);
[[nodiscard]] CanFrame encode(const SafeStateRequest& request);

/// Each returns nullopt if the frame is a different message or its payload is malformed.
[[nodiscard]] std::optional<Heartbeat> decode_heartbeat(const CanFrame& frame) noexcept;
[[nodiscard]] std::optional<SafeStateRequest> decode_safe_state_request(const CanFrame& frame) noexcept;

}  // namespace zerometal
