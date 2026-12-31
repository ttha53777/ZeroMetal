#include "zerometal/protocol.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>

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
