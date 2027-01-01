#include "boot_options.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <string_view>

namespace {

using namespace std::chrono_literals;
using zerometal::cli::BootOptions;
using zerometal::cli::Fault;
using zerometal::cli::FaultKind;
using zerometal::cli::find_conflict;
using zerometal::cli::parse_fault;

TEST(ParseFault, AcceptsCrashAndMute) {
  EXPECT_EQ(parse_fault("crash:braking@2s"), (Fault{.kind = FaultKind::crash, .ecu = "braking", .time = 2s}));
  EXPECT_EQ(parse_fault("mute:safety@500ms"),
            (Fault{.kind = FaultKind::mute, .ecu = "safety", .time = 500ms}));
}

TEST(ParseFault, RejectsEverythingElse) {
  for (const std::string_view text :
       {"", "crash", "crash:braking", "crash@1s", "braking@1s", "crash@1s:braking", "delay:braking@1s",
        "crash:steering@1s", "crash:@1s", "crash:braking@", "crash:braking@1", "crash:braking@1s@2s"}) {
    EXPECT_EQ(parse_fault(text), std::nullopt) << text;
  }
}

TEST(FindConflict, RequiresFaultsBeforeTheEndOfTheRun) {
  BootOptions options{.interface = "vcan0", .duration = 1s, .faults = {*parse_fault("crash:braking@999ms")}};
  EXPECT_EQ(find_conflict(options), std::nullopt);

  options.duration = 999ms;
  EXPECT_NE(find_conflict(options), std::nullopt);

  options.duration.reset();
  EXPECT_EQ(find_conflict(options), std::nullopt);
}

TEST(FindConflict, RejectsTheSameFaultTwice) {
  BootOptions options{.interface = "vcan0",
                      .duration = std::nullopt,
                      .faults = {*parse_fault("mute:braking@1s"), *parse_fault("crash:braking@2s"),
                                 *parse_fault("mute:safety@1s")}};
  EXPECT_EQ(find_conflict(options), std::nullopt);

  options.faults.push_back(*parse_fault("mute:braking@3s"));
  EXPECT_NE(find_conflict(options), std::nullopt);
}

}  // namespace
