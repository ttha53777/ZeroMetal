#include "zerometal/version.hpp"

#include <gtest/gtest.h>

namespace {

TEST(Version, MatchesProjectVersion) { EXPECT_EQ(zerometal::version(), ZEROMETAL_EXPECTED_VERSION); }

}  // namespace
