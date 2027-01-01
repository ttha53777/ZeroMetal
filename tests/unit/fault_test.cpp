#include "zerometal/fault.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace {

using namespace std::chrono_literals;
using zerometal::Fault;
using zerometal::FaultKind;
using zerometal::format_fault;
using zerometal::format_fault_without_time;
using zerometal::parse_fault;
using zerometal::parse_fault_without_time;

TEST(Fault, ParsesEveryKind) {
  EXPECT_EQ(parse_fault("crash@2s"), (Fault{.kind = FaultKind::crash, .time = 2s}));
  EXPECT_EQ(parse_fault("mute@500ms"), (Fault{.kind = FaultKind::mute, .time = 500ms}));
  EXPECT_EQ(parse_fault("freeze@1s"), (Fault{.kind = FaultKind::freeze, .time = 1s}));
  EXPECT_EQ(parse_fault("drop@1s=1%"), (Fault{.kind = FaultKind::drop, .time = 1s, .percent = 1}));
  EXPECT_EQ(parse_fault("malform@1s=100%"), (Fault{.kind = FaultKind::malform, .time = 1s, .percent = 100}));
  EXPECT_EQ(parse_fault("delay@1s=50ms"), (Fault{.kind = FaultKind::delay, .time = 1s, .delay = 50ms}));
  EXPECT_EQ(parse_fault("overrun@1s=5ms"), (Fault{.kind = FaultKind::overrun, .time = 1s, .delay = 5ms}));
}

TEST(Fault, RejectsEverythingElse) {
  for (const std::string_view text : {"",
                                      "@1s",
                                      "crash",
                                      "crash@",
                                      "crash@1",
                                      "crash@1s=",
                                      "crash@1s=1%",
                                      "mute@1s=1s",
                                      "freeze@1s=1s",
                                      "drop@1s",
                                      "drop@1s=",
                                      "drop@1s=%",
                                      "drop@1s=0%",
                                      "drop@1s=101%",
                                      "drop@1s=-5%",
                                      "drop@1s=5",
                                      "drop@1s=5 %",
                                      "drop@=5%",
                                      "drop@1s=99999999999%",
                                      "drop@1s=50ms",
                                      "malform@1s",
                                      "delay@1s",
                                      "delay@1s=0ms",
                                      "delay@1s=5%",
                                      "delay@1s=5ms=5ms",
                                      "overrun@1s",
                                      "overrun@1s=5%",
                                      "melt@1s",
                                      "Crash@1s"}) {
    EXPECT_EQ(parse_fault(text), std::nullopt) << text;
  }
}

TEST(Fault, ParsesFaultsWithoutTime) {
  for (const std::string_view text : {"crash", "mute", "freeze"}) {
    const auto fault = parse_fault_without_time(text);
    ASSERT_TRUE(fault.has_value()) << text;
    EXPECT_EQ(fault->kind, parse_fault(std::string{text} + "@1s")->kind);
  }
  EXPECT_EQ(parse_fault_without_time("drop=30%")->percent, 30U);
  EXPECT_EQ(parse_fault_without_time("overrun=5ms")->delay, 5ms);

  for (const std::string_view text : {"", "drop", "drop=", "=30%", "crash=1%", "crash@2s", "drop@1s=30%",
                                      "drop=30%@1s", "drop=30%=30%", "melt"}) {
    EXPECT_EQ(parse_fault_without_time(text), std::nullopt) << text;
  }
}

TEST(Fault, FormatIsInverseOfParse) {
  for (const std::string_view text : {"crash@2s", "mute@500ms", "freeze@1s", "drop@1s=1%", "malform@1s=100%",
                                      "delay@1s=50ms", "overrun@1s=5ms"}) {
    const auto fault = parse_fault(text);
    ASSERT_TRUE(fault.has_value()) << text;
    EXPECT_EQ(format_fault(*fault), text);
  }
  for (const std::string_view text : {"crash", "drop=30%", "malform=100%", "delay=50ms", "overrun=5ms"}) {
    const auto fault = parse_fault_without_time(text);
    ASSERT_TRUE(fault.has_value()) << text;
    EXPECT_EQ(format_fault_without_time(*fault), text);
  }
}

}  // namespace
