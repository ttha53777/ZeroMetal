#include "cli.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "zerometal/version.hpp"

namespace {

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
      {{"boot", "vehicle.yaml"}, "unknown option: vehicle.yaml"},
      {{"boot", "--interface"}, "missing value for --interface"},
      {{"boot", "--interface", ""}, "missing value for --interface"},
      {{"boot", "--duration", "soon"}, "invalid duration: soon"},
      {{"boot", "--fault", "crash:braking@1s"}, "unknown option: --fault"},
      {{"status", "--duration", "1s"}, "unknown option: --duration"},
  };
  for (const auto& [args, message] : cases) {
    const auto result = run(args);

    EXPECT_EQ(result.status, zerometal::cli::exit_usage_error) << message;
    EXPECT_TRUE(result.out.empty()) << message;
    EXPECT_TRUE(result.err.starts_with("zerometal: " + message + "\n")) << result.err;
  }
}

TEST(ParseDuration, AcceptsMillisecondsAndSeconds) {
  using namespace std::chrono_literals;
  using zerometal::cli::parse_duration;

  EXPECT_EQ(parse_duration("1ms"), 1ms);
  EXPECT_EQ(parse_duration("30s"), 30s);
  EXPECT_EQ(parse_duration("999999999s"), 999999999s);
}

TEST(ParseDuration, RejectsEverythingElse) {
  for (const std::string_view text : {"", "s", "10", "0s", "-1s", "+1s", "1.5s", "1 s", "1m", "1sec",
                                      "1000000000s", "99999999999999999999s"}) {
    EXPECT_EQ(zerometal::cli::parse_duration(text), std::nullopt) << text;
  }
}

}  // namespace
