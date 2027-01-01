#include "zerometal/protocol.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <stdexcept>

#include "zerometal/physical_signal.hpp"

namespace zerometal {
namespace {

constexpr std::uint32_t safe_state_request_id = 0x010;
constexpr std::uint32_t heartbeat_base_id = 0x100;
constexpr std::uint32_t max_ecu_id = 0xFF;
constexpr std::uint32_t sensor_value_base_id = 0x200;
constexpr std::uint32_t max_sensor = 0xFF;
constexpr std::size_t payload_size = 2;
constexpr std::size_t sensor_value_size = 5;
constexpr std::uint32_t vehicle_motion_id = first_physical_signal_id;
constexpr std::uint32_t actuator_command_base_id = first_physical_signal_id;
constexpr std::size_t actuator_command_size = 4;
constexpr std::size_t vehicle_motion_size = 8;

/// Writes a number with its highest byte first.
template <std::size_t size>
void write_number(std::span<std::byte, size> target, std::uint32_t number) {
  for (std::size_t i = size; i > 0; --i) {
    target[i - 1] = static_cast<std::byte>(number & 0xFFU);
    number >>= 8U;
  }
}

std::uint32_t read_number(std::span<const std::byte> data) {
  std::uint32_t number = 0;
  for (const auto byte : data) {
    number = number << 8U | std::to_integer<std::uint32_t>(byte);
  }
  return number;
}

CanFrame make_frame(std::uint32_t id, std::span<const std::byte> data) {
  const auto frame = CanFrame::create(id, data);
  if (!frame) {
    throw std::logic_error{"protocol message does not fit a CAN frame"};
  }
  return *frame;
}

}  // namespace

std::string_view to_string(EcuState state) noexcept {
  switch (state) {
    case EcuState::starting:
      return "starting";
    case EcuState::operational:
      return "operational";
    case EcuState::safe_state:
      return "safe state";
  }
  return "unknown";
}

std::string_view to_string(SafetyFaultKind kind) noexcept {
  switch (kind) {
    case SafetyFaultKind::startup_timeout:
      return "startup timeout";
    case SafetyFaultKind::heartbeat_timeout:
      return "heartbeat timeout";
  }
  return "unknown fault";
}

CanFrame encode(const Heartbeat& heartbeat) {
  const std::array<std::byte, payload_size> data{static_cast<std::byte>(heartbeat.state),
                                                 static_cast<std::byte>(heartbeat.sequence)};
  return make_frame(heartbeat_base_id + static_cast<std::uint32_t>(heartbeat.sender), data);
}

CanFrame encode(const SafeStateRequest& request) {
  const std::array<std::byte, payload_size> data{static_cast<std::byte>(request.kind),
                                                 static_cast<std::byte>(request.ecu)};
  return make_frame(safe_state_request_id, data);
}

CanFrame encode(const SensorValue& value) {
  std::array<std::byte, sensor_value_size> data{};
  write_number(std::span{data}.first<4>(), static_cast<std::uint32_t>(value.value));
  data.back() = static_cast<std::byte>(value.counter);
  return make_frame(sensor_value_base_id + value.sensor, data);
}

CanFrame encode(const ActuatorCommand& command) {
  std::array<std::byte, actuator_command_size> data{};
  write_number(std::span{data}, static_cast<std::uint32_t>(command.force));
  return make_frame(actuator_command_base_id + static_cast<std::uint32_t>(command.ecu), data);
}

CanFrame encode(const VehicleMotion& motion) {
  std::array<std::byte, vehicle_motion_size> data{};
  write_number(std::span{data}.subspan<0, 2>(), motion.speed);
  write_number(std::span{data}.subspan<2, 2>(), motion.brake_demand);
  write_number(std::span{data}.subspan<4, 4>(), motion.distance);
  return make_frame(vehicle_motion_id, data);
}

std::optional<Heartbeat> decode_heartbeat(const CanFrame& frame) noexcept {
  const auto data = frame.data();
  if (frame.id() <= heartbeat_base_id || frame.id() > heartbeat_base_id + max_ecu_id ||
      data.size() != payload_size || data.front() > static_cast<std::byte>(EcuState::safe_state)) {
    return std::nullopt;
  }
  return Heartbeat{.sender = static_cast<EcuId>(frame.id() - heartbeat_base_id),
                   .state = static_cast<EcuState>(data.front()),
                   .sequence = std::to_integer<std::uint8_t>(data.back())};
}

std::optional<SafeStateRequest> decode_safe_state_request(const CanFrame& frame) noexcept {
  const auto data = frame.data();
  if (frame.id() != safe_state_request_id || data.size() != payload_size ||
      data.front() > static_cast<std::byte>(SafetyFaultKind::heartbeat_timeout)) {
    return std::nullopt;
  }
  return SafeStateRequest{.kind = static_cast<SafetyFaultKind>(data.front()),
                          .ecu = static_cast<EcuId>(data.back())};
}

std::optional<SensorValue> decode_sensor_value(const CanFrame& frame) noexcept {
  const auto data = frame.data();
  if (frame.id() < sensor_value_base_id || frame.id() > sensor_value_base_id + max_sensor ||
      data.size() != sensor_value_size) {
    return std::nullopt;
  }
  return SensorValue{.sensor = static_cast<std::uint8_t>(frame.id() - sensor_value_base_id),
                     .value = static_cast<std::int32_t>(read_number(data.first(sensor_value_size - 1))),
                     .counter = std::to_integer<std::uint8_t>(data.back())};
}

std::optional<ActuatorCommand> decode_actuator_command(const CanFrame& frame) noexcept {
  const auto data = frame.data();
  if (frame.id() <= actuator_command_base_id || frame.id() > actuator_command_base_id + max_ecu_id ||
      data.size() != actuator_command_size) {
    return std::nullopt;
  }
  return ActuatorCommand{.ecu = static_cast<EcuId>(frame.id() - actuator_command_base_id),
                         .force = static_cast<std::int32_t>(read_number(data))};
}

std::optional<VehicleMotion> decode_vehicle_motion(const CanFrame& frame) noexcept {
  const auto data = frame.data();
  if (frame.id() != vehicle_motion_id || data.size() != vehicle_motion_size) {
    return std::nullopt;
  }
  return VehicleMotion{.speed = static_cast<std::uint16_t>(read_number(data.first(2))),
                       .brake_demand = static_cast<std::uint16_t>(read_number(data.subspan(2, 2))),
                       .distance = read_number(data.subspan(4))};
}

}  // namespace zerometal
