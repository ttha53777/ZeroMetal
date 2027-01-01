#include "zerometal/duration.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <string_view>

namespace {

using namespace std::chrono_literals;
using zerometal::format_duration;
using zerometal::parse_duration;

TEST(Duration, ParsesMillisecondsAndSeconds) {
  EXPECT_EQ(parse_duration("1ms"), 1ms);
  EXPECT_EQ(parse_duration("30s"), 30s);
  EXPECT_EQ(parse_duration("999999999s"), 999999999s);
}

TEST(Duration, RejectsEverythingElse) {
  for (const std::string_view text : {"", "s", "10", "0s", "-1s", "+1s", "1.5s", "1 s", "1m", "1sec",
                                      "1000000000s", "99999999999999999999s"}) {
    EXPECT_EQ(parse_duration(text), std::nullopt) << text;
  }
}

TEST(Duration, FormatIsInverseOfParse) {
  for (const auto duration : {1ms, 999ms, 1000ms, 1500ms, 999999999ms}) {
    EXPECT_EQ(parse_duration(format_duration(duration)), duration);
  }
  EXPECT_EQ(parse_duration(format_duration(999999999s)), 999999999s);
}

}  // namespace
