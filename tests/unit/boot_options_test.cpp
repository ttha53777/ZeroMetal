#include "boot_options.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::chrono_literals;
using zerometal::Duration;
using zerometal::FaultKind;
using zerometal::cli::BootOptions;
using zerometal::cli::built_in_vehicle;
using zerometal::cli::EcuFault;
using zerometal::cli::find_conflict;

std::optional<EcuFault> parse_ecu_fault(std::string_view text) {
  return zerometal::cli::parse_ecu_fault(text, built_in_vehicle());
}

TEST(ParseEcuFault, AcceptsFaultsOfKnownEcus) {
  EXPECT_EQ(parse_ecu_fault("crash:braking@2s"),
            (EcuFault{.ecu = "braking", .fault = {.kind = FaultKind::crash, .time = 2s}}));
  EXPECT_EQ(parse_ecu_fault("drop:safety@500ms=30%"),
            (EcuFault{.ecu = "safety", .fault = {.kind = FaultKind::drop, .time = 500ms, .percent = 30}}));
}

TEST(ParseEcuFault, RejectsEverythingElse) {
  for (const std::string_view text :
       {"", "crash", "crash:braking", "crash@1s", "braking@1s", "crash@1s:braking", "melt:braking@1s",
        "crash:steering@1s", "crash:@1s", "crash:braking@", "crash:braking@1s@2s", "drop:braking@1s"}) {
    EXPECT_EQ(parse_ecu_fault(text), std::nullopt) << text;
  }
}

BootOptions options_with(const std::vector<std::string_view>& faults, std::optional<Duration> duration) {
  BootOptions options;
  options.duration = duration;
  for (const auto text : faults) {
    options.faults.push_back(*parse_ecu_fault(text));
  }
  return options;
}

TEST(FindConflict, RequiresFaultsBeforeTheEndOfTheRun) {
  EXPECT_EQ(find_conflict(options_with({"crash:braking@999ms"}, 1s)), std::nullopt);
  EXPECT_NE(find_conflict(options_with({"crash:braking@999ms"}, 999ms)), std::nullopt);
  EXPECT_EQ(find_conflict(options_with({"crash:braking@999ms"}, std::nullopt)), std::nullopt);
}

TEST(FindConflict, RejectsTheSameFaultTwice) {
  EXPECT_EQ(
      find_conflict(options_with({"mute:braking@1s", "crash:braking@2s", "mute:safety@1s"}, std::nullopt)),
      std::nullopt);
  EXPECT_NE(find_conflict(options_with({"drop:braking@1s=10%", "drop:braking@2s=20%"}, std::nullopt)),
            std::nullopt);
}

TEST(FindConflict, RejectsFaultsOfExternalEcus) {
  auto options = options_with({"mute:braking@1s"}, std::nullopt);
  for (auto& ecu : options.vehicle.ecus) {
    ecu.external = ecu.name == "braking";
  }
  EXPECT_EQ(find_conflict(options), "braking is external, so faults cannot be injected into it");

  options.faults = options_with({"mute:safety@1s"}, std::nullopt).faults;
  EXPECT_EQ(find_conflict(options), std::nullopt);
}

TEST(FindConflict, RejectsChecksThatCannotAllPass) {
  const auto conflict = [](const std::vector<std::string_view>& checks) {
    BootOptions options;
    for (const auto text : checks) {
      options.checks.push_back(*zerometal::cli::parse_check(text));
    }
    return find_conflict(options);
  };
  EXPECT_EQ(conflict({"safe-state-within=100ms", "stops-within=15m"}), std::nullopt);
  EXPECT_EQ(conflict({"stops-within=15m", "stays-operational"}), std::nullopt);
  EXPECT_NE(conflict({"stops-within=15m", "stays-operational", "stops-within=20m"}), std::nullopt);
  EXPECT_NE(conflict({"stays-operational", "safe-state-within=100ms"}), std::nullopt);
}

}  // namespace
