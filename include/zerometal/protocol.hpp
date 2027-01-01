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
[[nodiscard]] std::string_view to_string(SafetyFaultKind kind) noexcept;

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

/// A periodically sent measurement. Identifier 0x200 + sensor. What a sensor number and the unit of its value
/// mean is up to the ECUs that use it. See ValueMonitor for the use of the counter.
struct SensorValue {
  std::uint8_t sensor;
  std::int32_t value;
  std::uint8_t counter;  ///< Increases by one per value sent and wraps.

  friend bool operator==(const SensorValue&, const SensorValue&) = default;
};

[[nodiscard]] CanFrame encode(const Heartbeat& heartbeat);
[[nodiscard]] CanFrame encode(const SafeStateRequest& request);
[[nodiscard]] CanFrame encode(const SensorValue& value);

/// Each returns nullopt if the frame is a different message or its payload is malformed.
[[nodiscard]] std::optional<Heartbeat> decode_heartbeat(const CanFrame& frame) noexcept;
[[nodiscard]] std::optional<SafeStateRequest> decode_safe_state_request(const CanFrame& frame) noexcept;
[[nodiscard]] std::optional<SensorValue> decode_sensor_value(const CanFrame& frame) noexcept;

}  // namespace zerometal
