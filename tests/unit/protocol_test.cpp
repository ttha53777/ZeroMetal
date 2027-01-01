#include "zerometal/protocol.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

namespace {

using namespace zerometal;

TEST(Protocol, EncodesHeartbeatLayout) {
  const auto frame =
      encode(Heartbeat{.sender = EcuId::braking, .state = EcuState::safe_state, .sequence = 0xAB});

  EXPECT_EQ(frame.id(), 0x102U);
  EXPECT_TRUE(std::ranges::equal(frame.data(), std::array{std::byte{2}, std::byte{0xAB}}));
}

TEST(Protocol, EncodesSafeStateRequestLayout) {
  const auto frame =
      encode(SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::propulsion});

  EXPECT_EQ(frame.id(), 0x010U);
  EXPECT_TRUE(std::ranges::equal(frame.data(), std::array{std::byte{1}, std::byte{3}}));
}

TEST(Protocol, EncodesSensorValueLayout) {
  const auto frame = encode(SensorValue{.sensor = 0x12, .value = -2, .counter = 0xAB});

  EXPECT_EQ(frame.id(), 0x212U);
  EXPECT_TRUE(std::ranges::equal(frame.data(), std::array{std::byte{0xFF}, std::byte{0xFF}, std::byte{0xFF},
                                                          std::byte{0xFE}, std::byte{0xAB}}));
}

TEST(Protocol, DecodesEverySensorValue) {
  using Limits = std::numeric_limits<std::int32_t>;
  for (const std::int32_t number : {0, 1, -1, 0x12345678, Limits::min(), Limits::max()}) {
    const SensorValue value{.sensor = 0xFF, .value = number, .counter = 255};
    EXPECT_EQ(decode_sensor_value(encode(value)), value);
  }
}

TEST(Protocol, RejectsFramesThatAreNotSensorValues) {
  constexpr std::array<std::byte, 6> data{};
  const std::span bytes{data};

  EXPECT_TRUE(decode_sensor_value(CanFrame::create(0x200, bytes.first(5)).value()).has_value());
  EXPECT_EQ(decode_sensor_value(CanFrame::create(0x1FF, bytes.first(5)).value()), std::nullopt);
  EXPECT_EQ(decode_sensor_value(CanFrame::create(0x300, bytes.first(5)).value()), std::nullopt);
  EXPECT_EQ(decode_sensor_value(CanFrame::create(0x200, bytes.first(4)).value()), std::nullopt);
  EXPECT_EQ(decode_sensor_value(CanFrame::create(0x200, bytes).value()), std::nullopt);
}

TEST(Protocol, EncodesPhysicalSignals) {
  const ActuatorCommand command{.ecu = EcuId{0xFF}, .force = -6000};
  const auto command_frame = encode(command);
  EXPECT_EQ(command_frame.id(), 0x7FFU);
  EXPECT_TRUE(std::ranges::equal(
      command_frame.data(), std::array{std::byte{0xFF}, std::byte{0xFF}, std::byte{0xE8}, std::byte{0x90}}));
  EXPECT_EQ(decode_actuator_command(command_frame), command);

  const VehicleMotion motion{.speed = 0x0102, .brake_demand = 1000, .distance = 0x03040506};
  const auto motion_frame = encode(motion);
  EXPECT_EQ(motion_frame.id(), 0x700U);
  EXPECT_TRUE(std::ranges::equal(motion_frame.data(),
                                 std::array{std::byte{1}, std::byte{2}, std::byte{0x03}, std::byte{0xE8},
                                            std::byte{3}, std::byte{4}, std::byte{5}, std::byte{6}}));
  EXPECT_EQ(decode_vehicle_motion(motion_frame), motion);

  EXPECT_EQ(decode_actuator_command(motion_frame), std::nullopt);
  EXPECT_EQ(decode_vehicle_motion(command_frame), std::nullopt);
  EXPECT_EQ(decode_actuator_command(CanFrame::create(0x701, motion_frame.data()).value()), std::nullopt);
  EXPECT_EQ(decode_vehicle_motion(CanFrame::create(0x700, command_frame.data()).value()), std::nullopt);
}

TEST(Protocol, DecodesWhatItEncodes) {
  const Heartbeat heartbeat{.sender = EcuId{0xFF}, .state = EcuState::operational, .sequence = 255};
  const SafeStateRequest request{.kind = SafetyFaultKind::startup_timeout, .ecu = EcuId::safety};

  EXPECT_EQ(decode_heartbeat(encode(heartbeat)), heartbeat);
  EXPECT_EQ(decode_safe_state_request(encode(request)), request);
}

TEST(Protocol, DoesNotConfuseMessages) {
  EXPECT_EQ(decode_heartbeat(encode(SafeStateRequest{})), std::nullopt);
  EXPECT_EQ(decode_safe_state_request(encode(Heartbeat{.sender = EcuId::safety, .state = {}, .sequence = 0})),
            std::nullopt);
}

TEST(Protocol, RejectsMalformedFrames) {
  constexpr std::array bad_enum{std::byte{3}, std::byte{0}};
  constexpr std::array valid{std::byte{0}, std::byte{0}, std::byte{0}};
  const auto payload = std::span{valid}.first(2);

  EXPECT_EQ(decode_heartbeat(CanFrame::create(0x100, payload).value()), std::nullopt);
  EXPECT_EQ(decode_heartbeat(CanFrame::create(0x200, payload).value()), std::nullopt);
  EXPECT_EQ(decode_heartbeat(CanFrame::create(0x101, valid).value()), std::nullopt);
  EXPECT_EQ(decode_heartbeat(CanFrame::create(0x101, {}).value()), std::nullopt);
  EXPECT_EQ(decode_heartbeat(CanFrame::create(0x101, bad_enum).value()), std::nullopt);
  EXPECT_EQ(decode_safe_state_request(CanFrame::create(0x010, {}).value()), std::nullopt);
  EXPECT_EQ(decode_safe_state_request(CanFrame::create(0x010, bad_enum).value()), std::nullopt);
}

}  // namespace
