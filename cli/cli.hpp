#pragma once

#include <iosfwd>
#include <span>
#include <string_view>

namespace zerometal::cli {

inline constexpr int exit_success = 0;
inline constexpr int exit_failure = 1;
inline constexpr int exit_usage_error = 2;
/// A check did not pass, but the machine stalled or its clock was set, so the vehicle may not be at fault.
inline constexpr int exit_inconclusive = 3;

/// Executes the command line in `args` (excluding the program name) and returns the exit status.
/// Throws std::system_error if a command cannot use the CAN interface or start a process.
[[nodiscard]] int run(std::span<const std::string_view> args, std::ostream& out, std::ostream& err);

}  // namespace zerometal::cli
