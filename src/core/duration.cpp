#include "zerometal/duration.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace zerometal {

std::optional<Duration> parse_duration(std::string_view text) noexcept {
  constexpr std::size_t max_digits = 9;  // Keeps the result within the range of Duration.
  const auto digits = std::min(text.find_first_not_of("0123456789"), text.size());
  const auto unit = text.substr(digits);
  if (digits == 0 || digits > max_digits || (unit != "ms" && unit != "s")) {
    return std::nullopt;
  }
  std::int64_t count = 0;
  const auto number = text.substr(0, digits);
  std::from_chars(number.data(), number.data() + number.size(), count);
  if (count == 0) {
    return std::nullopt;
  }
  return unit == "s" ? Duration{std::chrono::seconds{count}} : Duration{std::chrono::milliseconds{count}};
}

std::string format_duration(Duration duration) {
  const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
  return milliseconds % 1000 == 0 ? std::to_string(milliseconds / 1000) + "s"
                                  : std::to_string(milliseconds) + "ms";
}

}  // namespace zerometal
