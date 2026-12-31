#pragma once

#include <iosfwd>
#include <span>
#include <string_view>

namespace zerometal::cli {

inline constexpr int exit_success = 0;
inline constexpr int exit_usage_error = 2;

/// Executes the command line in `args` (excluding the program name) and returns the exit status.
[[nodiscard]] int run(std::span<const std::string_view> args, std::ostream& out, std::ostream& err);

}  // namespace zerometal::cli
