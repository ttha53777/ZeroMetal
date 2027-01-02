#include "cli.hpp"

#include <gtest/gtest.h>

#include <array>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "zerometal/version.hpp"

namespace {

constexpr std::string_view split_brakes = ZEROMETAL_CONFIGS "/split-brakes.json";

struct Result {
  int status;
  std::string out;
  std::string err;
};

Result run(std::span<const std::string_view> args) {
  std::ostringstream out;
  std::ostringstream err;
  const int status = zerometal::cli::run(args, out, err);
  return {status, out.str(), err.str()};
}

TEST(Cli, ReportsVersion) {
  const std::array<std::string_view, 1> args{"--version"};
  const auto result = run(args);

  EXPECT_EQ(result.status, zerometal::cli::exit_success);
  EXPECT_EQ(result.out, "zerometal " + std::string{zerometal::version()} + "\n");
  EXPECT_TRUE(result.err.empty());
}

TEST(Cli, PrintsHelp) {
  const std::array<std::string_view, 1> args{"--help"};
  const auto result = run(args);

  EXPECT_EQ(result.status, zerometal::cli::exit_success);
  EXPECT_NE(result.out.find("Usage:"), std::string::npos);
}

TEST(Cli, RejectsMissingArguments) {
  const auto result = run({});

  EXPECT_EQ(result.status, zerometal::cli::exit_usage_error);
  EXPECT_TRUE(result.out.empty());
}

TEST(Cli, RejectsInvalidCommandLines) {
  using Args = std::vector<std::string_view>;
  const std::vector<std::pair<Args, std::string>> cases{
      {{"launch"}, "unknown command: launch"},
      {{"--version", "boot"}, "unknown command: --version"},
      {{"boot", "missing.json"}, "missing.json: cannot be read"},
      {{"status", "missing.json"}, "missing.json: cannot be read"},
      {{"boot", "--duration", "1s", "vehicle.json"}, "unknown option: vehicle.json"},
      {{"boot", split_brakes, "--fault", "mute:braking@1s"}, "invalid fault: mute:braking@1s"},
      {{"boot", split_brakes, "--fault", "crash:rear-brakes@1s"},
       "cannot run: the same fault is given twice for rear-brakes"},
      {{"boot", split_brakes, "--duration", "2s"},
       "cannot run: the fault at 2s is not before the end of the run"},
      {{"boot", "--interface"}, "missing value for --interface"},
      {{"boot", "--interface", ""}, "missing value for --interface"},
      {{"boot", "--duration", "soon"}, "invalid duration: soon"},
      {{"boot", "--fault", "crash:steering@1s"}, "invalid fault: crash:steering@1s"},
      {{"boot", "--fault", "drop:braking@1s"}, "invalid fault: drop:braking@1s"},
      {{"boot", "--fault", "mute:braking@1s", "--duration", "1s"},
       "cannot run: the fault at 1s is not before the end of the run"},
      {{"boot", "--check", "stops-within=15"}, "invalid check: stops-within=15"},
      {{"boot", "--check", "stops-within=15m", "--check", "stops-within=9m"},
       "cannot run: the same check is given twice: stops-within=15m and stops-within=9m"},
      {{"boot", "--check"}, "missing value for --check"},
      {{"boot", "--send", "601#"}, "invalid send: 601#"},
      {{"trace", "--send", "601#@1s"}, "unknown option: --send"},
      {{"status", "--check", "stays-operational"}, "unknown option: --check"},
      {{"trace", "--check", "stays-operational"}, "unknown option: --check"},
      {{"status", "--fault", "crash:braking@1s"}, "unknown option: --fault"},
      {{"status", "--duration", "1s"}, "unknown option: --duration"},
      {{"status", "--record", "a.log"}, "unknown option: --record"},
      {{"boot", "--from", "a.log"}, "unknown option: --from"},
      {{"trace", "--events", "a.jsonl"}, "unknown option: --events"},
      {{"boot", "--events"}, "missing value for --events"},
      {{"trace", "--capture", "a"}, "unknown option: --capture"},
      {{"boot", "--capture"}, "missing value for --capture"},
      {{"replay"}, "missing capture for replay"},
      {{"replay", "--program", "a"}, "missing capture for replay"},
      {{"replay", "a", "--interface", "vcan0"}, "unknown option: --interface"},
      {{"replay", "a", "--program"}, "missing value for --program"},
      {{"boot", "--record"}, "missing value for --record"},
      {{"trace", "--fault", "mute:braking@1s"}, "unknown option: --fault"},
      {{"trace", "--from", "a.log", "--duration", "1s"}, "cannot be combined with other options: --from"},
      {{"trace", "--interface", "vcan0", "--from", "a.log"}, "cannot be combined with other options: --from"},
      {{"inspect"}, "wrong number of arguments for inspect"},
      {{"inspect", "braking", "safety"}, "wrong number of arguments for inspect"},
      {{"inspect", "--interface", "vcan0"}, "wrong number of arguments for inspect"},
      {{"fault", "braking"}, "wrong number of arguments for fault"},
      {{"fault", "braking", "crash@1s"}, "invalid fault: crash@1s"},
      {{"fault", "braking", "drop"}, "invalid fault: drop"},
      {{"shutdown", "now"}, "wrong number of arguments for shutdown"},
      {{"shutdown", "--duration", "1s"}, "unknown option: --duration"},
      {{"shutdown", "--interface"}, "missing value for --interface"},
  };
  for (const auto& [args, message] : cases) {
    const auto result = run(args);

    EXPECT_EQ(result.status, zerometal::cli::exit_usage_error) << message;
    EXPECT_TRUE(result.out.empty()) << message;
    EXPECT_TRUE(result.err.starts_with("zerometal: " + message + "\n")) << result.err;
  }
}

}  // namespace
