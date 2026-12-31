#include "cli.hpp"

#include <gtest/gtest.h>

#include <array>
#include <sstream>
#include <string>
#include <string_view>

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

TEST(Cli, RejectsCommandsThatAreNotImplemented) {
  const std::array<std::string_view, 2> args{"boot", "vehicle.yaml"};
  const auto result = run(args);

  EXPECT_EQ(result.status, zerometal::cli::exit_usage_error);
  EXPECT_NE(result.err.find("unrecognized arguments: boot vehicle.yaml"), std::string::npos);
}

}  // namespace
