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
  EXPECT_EQ(format_report({.time = time,
                           .content = CycleTiming{.cycles = 200,
                                                  .start_delay = {.p50 = 1us, .p99 = 2us, .max = 3us},
                                                  .duration = {.p50 = 4us, .p99 = 5us, .max = 6us}}}),
            "1436509052249713 timing 200 1 2 3 4 5 6");
  EXPECT_EQ(
      format_report({.time = time,
                     .content = ForwardedFrames{.from_ecu = 1, .to_ecu = 2, .lost = 3, .unsupported = 4}}),
      "1436509052249713 forwarded 1 2 3 4");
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
  const EcuReport timing{.time = time,
                         .content = CycleTiming{.cycles = std::numeric_limits<std::uint64_t>::max(),
                                                .start_delay = {.p50 = 0us, .p99 = 20us, .max = 4294967295us},
                                                .duration = {.p50 = 7us, .p99 = 7us, .max = 8us}}};
  EXPECT_EQ(parse_report(format_report(timing)), timing);
  const EcuReport forwarded{
      .time = time,
      .content = ForwardedFrames{
          .from_ecu = std::numeric_limits<std::uint64_t>::max(), .to_ecu = 0, .lost = 1, .unsupported = 9}};
  EXPECT_EQ(parse_report(format_report(forwarded)), forwarded);
}

TEST(EcuReport, RejectsEverythingElse) {
  for (const std::string_view text : {"",
                                      "1",
                                      "1 ",
                                      "state operational",
                                      " state operational",
                                      "x state operational",
                                      "1 state",
                                      "1 state broken",
                                      "1 state operational ",
                                      "1 fault mute",
                                      "1 fault melt@1s",
                                      "1 missed-deadlines",
                                      "1 missed-deadlines ",
                                      "1 missed-deadlines -1",
                                      "1 missed-deadlines 1 ",
                                      "1 missed-deadlines 18446744073709551616",
                                      "99999999999999999999 state operational",
                                      "1 forwarded",
                                      "1 forwarded 1 2 3",
                                      "1 forwarded 1 2 3 ",
                                      "1 forwarded 1 2 3 4 5",
                                      "1 forwarded 1 2 3 4 ",
                                      "1 forwarded 1 2 -3 4",
                                      "1 timing",
                                      "1 timing ",
                                      "1 timing 200 1 2 3 4 5",
                                      "1 timing 200 1 2 3 4 5 6 7",
                                      "1 timing 200 1 2 3 4 5 6 ",
                                      "1 timing 200  2 3 4 5 6",
                                      "1 timing x 1 2 3 4 5 6",
                                      "1 timing 200 1 2 3 4 5 -6",
                                      "1 timing 200 1 2 3 4 5 4294967296"}) {
    EXPECT_EQ(parse_report(text), std::nullopt) << text;
  }
}

}  // namespace
