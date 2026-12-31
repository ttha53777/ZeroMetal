#include "zerometal/can_frame.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace {

using zerometal::CanFrame;

TEST(CanFrame, DefaultIsEmptyWithIdZero) {
  const CanFrame frame;

  EXPECT_EQ(frame.id(), 0U);
  EXPECT_TRUE(frame.data().empty());
}

TEST(CanFrame, StoresIdAndData) {
  const std::array data{std::byte{0xDE}, std::byte{0xAD}, std::byte{0x00}};
  const auto frame = CanFrame::create(0x123, data);

  ASSERT_TRUE(frame.has_value());
  EXPECT_EQ(frame->id(), 0x123U);
  EXPECT_TRUE(std::ranges::equal(frame->data(), data));
}

TEST(CanFrame, AcceptsLimits) {
  const std::array<std::byte, CanFrame::max_data_size> data{};
  const auto frame = CanFrame::create(0x7FF, data);

  ASSERT_TRUE(frame.has_value());
  EXPECT_EQ(frame->data().size(), 8U);
}

TEST(CanFrame, RejectsIdAboveElevenBits) {
  EXPECT_FALSE(CanFrame::create(0x800, {}).has_value());
  // Would alias a valid identifier if it were truncated to 16 bits.
  EXPECT_FALSE(CanFrame::create(0x10001, {}).has_value());
}

TEST(CanFrame, RejectsMoreThanEightBytes) {
  const std::array<std::byte, 9> data{};

  EXPECT_FALSE(CanFrame::create(0x1, data).has_value());
}

TEST(CanFrame, ComparesIdSizeAndContent) {
  const std::array one_zero{std::byte{0}};
  const std::array two_zeros{std::byte{0}, std::byte{0}};
  const std::array one_set{std::byte{1}};
  const auto frame = CanFrame::create(0x1, one_zero);

  EXPECT_EQ(frame, CanFrame::create(0x1, one_zero));
  EXPECT_NE(frame, CanFrame::create(0x2, one_zero));
  EXPECT_NE(frame, CanFrame::create(0x1, two_zeros));
  EXPECT_NE(frame, CanFrame::create(0x1, one_set));
}

}  // namespace
