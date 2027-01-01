#pragma once

#include <iosfwd>
#include <optional>
#include <span>
#include <string_view>

#include "zerometal/clock.hpp"

namespace zerometal::cli {

inline constexpr int exit_success = 0;
inline constexpr int exit_failure = 1;
inline constexpr int exit_usage_error = 2;

/// Executes the command line in `args` (excluding the program name) and returns the exit status.
/// Throws std::system_error if a command cannot use the CAN interface or start a process.
[[nodiscard]] int run(std::span<const std::string_view> args, std::ostream& out, std::ostream& err);

/// Parses a positive whole number of at most nine digits followed by `ms` or `s`, such as `500ms`.
[[nodiscard]] std::optional<Duration> parse_duration(std::string_view text) noexcept;

}  // namespace zerometal::cli
