#include "zerometal/can_log.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::chrono_literals;
using zerometal::CanFrame;
using zerometal::format_log_line;
using zerometal::LogTime;
using zerometal::parse_log_line;
using zerometal::TimedFrame;

TimedFrame entry(std::chrono::microseconds time, std::uint32_t id, std::initializer_list<int> data) {
  std::vector<std::byte> bytes;
  for (const int byte : data) {
    bytes.push_back(static_cast<std::byte>(byte));
  }
  return {.time = LogTime{time}, .frame = CanFrame::create(id, bytes).value()};
}

TEST(CanLog, WritesTheFormatOfCandump) {
  EXPECT_EQ(format_log_line(entry(1436509052249713us, 0x123, {0xDE, 0xAD, 0xBE, 0xEF}), "vcan0"),
            "(1436509052.249713) vcan0 123#DEADBEEF");
  EXPECT_EQ(format_log_line(entry(5us, 0x00A, {}), "can1"), "(0000000000.000005) can1 00A#");
}

TEST(CanLog, ReadsWhatItWrites) {
  for (const auto& original : {entry(1436509052249713us, 0x7FF, {0, 1, 2, 3, 4, 5, 6, 255}),
                               entry(0us, 0, {}), entry(1s, 0x101, {9})}) {
    EXPECT_EQ(parse_log_line(format_log_line(original, "vcan0")), original);
  }
}

TEST(CanLog, ReadsLowerCaseAndDirection) {
  EXPECT_EQ(parse_log_line("(1.000000) vcan0 12a#beef"), entry(1s, 0x12A, {0xBE, 0xEF}));
  EXPECT_EQ(parse_log_line("(1.000000) vcan0 123#01 R"), entry(1s, 0x123, {1}));
  EXPECT_EQ(parse_log_line("(1.000000) vcan0 123#01 T"), entry(1s, 0x123, {1}));
}

TEST(CanLog, RejectsEverythingElse) {
  for (const std::string_view line : {"",
                                      "#",
                                      "(",
                                      "(1.000000)",
                                      "(1.000000) ",
                                      "(1.000000) vcan0",
                                      "(1.000000) vcan0 ",
                                      "(1.000000)  123#01",
                                      "1.000000 vcan0 123#01",
                                      "(1) vcan0 123#01",
                                      "(1.5) vcan0 123#01",
                                      "(-1.000000) vcan0 123#01",
                                      "(.000000) vcan0 123#01",
                                      "(1.00000x) vcan0 123#01",
                                      "(9999999999999.000000) vcan0 123#01",
                                      "(1.000000) vcan0 800#01",
                                      "(1.000000) vcan0 12#01",
                                      "(1.000000) vcan0 00000123#01",
                                      "(1.000000) vcan0 123#R",
                                      "(1.000000) vcan0 123##001",
                                      "(1.000000) vcan0 123#1",
                                      "(1.000000) vcan0 123#0g",
                                      "(1.000000) vcan0 123#+1",
                                      "(1.000000) vcan0 123#010203040506070809",
                                      "(1.000000) vcan0 123#01 X"}) {
    EXPECT_EQ(parse_log_line(line), std::nullopt) << line;
  }
}

}  // namespace
