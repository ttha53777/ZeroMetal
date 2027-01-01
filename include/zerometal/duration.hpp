#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "zerometal/clock.hpp"

namespace zerometal {

/// Parses a positive whole number of at most nine digits followed by `ms` or `s`, such as `500ms`.
[[nodiscard]] std::optional<Duration> parse_duration(std::string_view text) noexcept;

/// Inverse of parse_duration for the values it returns. Fractions of a millisecond are dropped.
[[nodiscard]] std::string format_duration(Duration duration);

}  // namespace zerometal
