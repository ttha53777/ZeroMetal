#include "zerometal/ecu_report.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

namespace {

using zerometal::EcuReport;
using zerometal::format_report;
using zerometal::parse_report;

TEST(EcuReport, ParseIsInverseOfFormat) {
  for (const std::uint64_t count :
       {std::uint64_t{0}, std::uint64_t{42}, std::numeric_limits<std::uint64_t>::max()}) {
    const EcuReport report{.missed_deadlines = count};
    EXPECT_EQ(parse_report(format_report(report)), report);
  }
}

TEST(EcuReport, RejectsEverythingElse) {
  for (const std::string_view text : {"", "missed-deadlines", "missed-deadlines ", "missed-deadlines -1",
                                      "missed-deadlines 1 ", "missed-deadlines 18446744073709551616", "1"}) {
    EXPECT_EQ(parse_report(text), std::nullopt) << text;
  }
}

}  // namespace
