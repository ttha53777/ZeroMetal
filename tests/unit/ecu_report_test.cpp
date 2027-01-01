#include "zerometal/ecu_report.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

constexpr LogTime time{1436509052249713us};

TEST(EcuReport, HasOneFormPerContent) {
  EXPECT_EQ(format_report({.time = time, .content = EcuState::safe_state}),
            "1436509052249713 state safe state");
  EXPECT_EQ(
      format_report({.time = time, .content = Fault{.kind = FaultKind::drop, .time = 2s, .percent = 30}}),
      "1436509052249713 fault drop@2s=30%");
  EXPECT_EQ(format_report({.time = time, .content = MissedDeadlines{7}}),
            "1436509052249713 missed-deadlines 7");
}

TEST(EcuReport, ParseIsInverseOfFormat) {
  for (const auto state : {EcuState::starting, EcuState::operational, EcuState::safe_state}) {
    const EcuReport report{.time = time, .content = state};
    EXPECT_EQ(parse_report(format_report(report)), report);
  }
  for (const auto& fault : {Fault{.kind = FaultKind::mute, .time = 1ms},
                            Fault{.kind = FaultKind::overrun, .time = 2s, .delay = 12ms}}) {
    const EcuReport report{.time = time, .content = fault};
    EXPECT_EQ(parse_report(format_report(report)), report);
  }
  for (const auto total : {std::uint64_t{0}, std::numeric_limits<std::uint64_t>::max()}) {
    const EcuReport report{.time = time, .content = MissedDeadlines{total}};
    EXPECT_EQ(parse_report(format_report(report)), report);
  }
}

TEST(EcuReport, RejectsEverythingElse) {
  for (const std::string_view text :
       {"", "1", "1 ", "state operational", " state operational", "x state operational", "1 state",
        "1 state broken", "1 state operational ", "1 fault mute", "1 fault melt@1s", "1 missed-deadlines",
        "1 missed-deadlines ", "1 missed-deadlines -1", "1 missed-deadlines 1 ",
        "1 missed-deadlines 18446744073709551616", "99999999999999999999 state operational"}) {
    EXPECT_EQ(parse_report(text), std::nullopt) << text;
  }
}

}  // namespace
