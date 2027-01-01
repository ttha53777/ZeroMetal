#include "zerometal/protocol.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <stdexcept>

namespace zerometal {
namespace {

constexpr std::uint32_t safe_state_request_id = 0x010;
constexpr std::uint32_t heartbeat_base_id = 0x100;
constexpr std::uint32_t max_ecu_id = 0xFF;
constexpr std::uint32_t sensor_value_base_id = 0x200;
constexpr std::uint32_t max_sensor = 0xFF;
constexpr std::size_t payload_size = 2;
constexpr std::size_t sensor_value_size = 5;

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
  const auto bits = static_cast<std::uint32_t>(value.value);
  const std::array<std::byte, sensor_value_size> data{
      static_cast<std::byte>(bits >> 24U), static_cast<std::byte>(bits >> 16U & 0xFFU),
      static_cast<std::byte>(bits >> 8U & 0xFFU), static_cast<std::byte>(bits & 0xFFU),
      static_cast<std::byte>(value.counter)};
  return make_frame(sensor_value_base_id + value.sensor, data);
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
  std::uint32_t bits = 0;
  for (const auto byte : data.first(sensor_value_size - 1)) {
    bits = bits << 8U | std::to_integer<std::uint32_t>(byte);
  }
  return SensorValue{.sensor = static_cast<std::uint8_t>(frame.id() - sensor_value_base_id),
                     .value = static_cast<std::int32_t>(bits),
                     .counter = std::to_integer<std::uint8_t>(data.back())};
}

}  // namespace zerometal
