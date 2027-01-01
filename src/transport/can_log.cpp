#include "zerometal/can_log.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <span>

namespace zerometal {
namespace {

constexpr std::int64_t microseconds_per_second = 1'000'000;
constexpr std::size_t fraction_digits = 6;
constexpr std::size_t id_digits = 3;

std::string pad(const std::string& digits, std::size_t width) {
  return std::string(digits.size() < width ? width - digits.size() : 0, '0') + digits;
}

void append_hex(std::string& text, std::uint32_t value, std::size_t digits) {
  constexpr std::string_view symbols = "0123456789ABCDEF";
  while (digits > 0) {
    --digits;
    text += symbols[value >> (4U * digits) & 0xFU];
  }
}

/// Parses digits only: no sign, no space and no more than the number can hold.
template <typename Number>
std::optional<Number> parse_digits(std::string_view text, int base) {
  constexpr std::string_view digits = "0123456789abcdefABCDEF";
  const auto allowed = base == 10 ? digits.substr(0, 10) : digits;
  Number number{};
  if (text.empty() || text.find_first_not_of(allowed) != std::string_view::npos ||
      std::from_chars(text.data(), text.data() + text.size(), number, base).ec != std::errc{}) {
    return std::nullopt;
  }
  return number;
}

/// Parses `<seconds>.<microseconds>`.
std::optional<LogTime> parse_time(std::string_view text) {
  constexpr std::size_t max_second_digits = 12;  // Keeps the result within the range of LogTime.
  const auto point = text.find('.');
  if (point > max_second_digits) {  // Also true without a point, as npos is the largest value.
    return std::nullopt;
  }
  const auto fraction_text = text.substr(point + 1);
  if (fraction_text.size() != fraction_digits) {
    return std::nullopt;
  }
  const auto seconds = parse_digits<std::int64_t>(text.substr(0, point), 10);
  const auto fraction = parse_digits<std::int64_t>(fraction_text, 10);
  if (!seconds || !fraction) {
    return std::nullopt;
  }
  return LogTime{std::chrono::microseconds{*seconds * microseconds_per_second + *fraction}};
}

}  // namespace

std::string format_frame(const CanFrame& frame) {
  std::string text;
  append_hex(text, frame.id(), id_digits);
  text += '#';
  for (const auto byte : frame.data()) {
    append_hex(text, std::to_integer<std::uint32_t>(byte), 2);
  }
  return text;
}

std::optional<CanFrame> parse_frame(std::string_view text) {
  // Extended identifiers have eight digits; remote frames have an `R` and CAN FD frames a second `#` here.
  if (text.size() <= id_digits || text[id_digits] != '#') {
    return std::nullopt;
  }
  const auto id = parse_digits<std::uint32_t>(text.substr(0, id_digits), 16);
  const auto hex = text.substr(id_digits + 1);
  std::array<std::byte, CanFrame::max_data_size> data{};
  if (!id || hex.size() % 2 != 0 || hex.size() / 2 > data.size()) {
    return std::nullopt;
  }
  for (std::size_t i = 0; i < hex.size() / 2; ++i) {
    const auto byte = parse_digits<std::uint8_t>(hex.substr(2 * i, 2), 16);
    if (!byte) {
      return std::nullopt;
    }
    data.at(i) = std::byte{*byte};
  }
  return CanFrame::create(*id, std::span{data}.first(hex.size() / 2));
}

std::string format_log_line(const TimedFrame& entry, std::string_view interface) {
  const auto time = entry.time.time_since_epoch().count();
  std::string line = "(";
  line += pad(std::to_string(time / microseconds_per_second), 10);
  line += "." + pad(std::to_string(time % microseconds_per_second), fraction_digits) + ") ";
  return line.append(interface).append(" ").append(format_frame(entry.frame));
}

std::optional<TimedFrame> parse_log_line(std::string_view line) {
  const auto time_end = line.find(") ");
  if (!line.starts_with('(') || time_end == std::string_view::npos) {
    return std::nullopt;
  }
  const auto rest = line.substr(time_end + 2);
  const auto interface_end = rest.find(' ');
  if (interface_end == 0 || interface_end == std::string_view::npos) {
    return std::nullopt;
  }
  auto text = rest.substr(interface_end + 1);
  // With `-x`, newer versions of candump add whether the frame was received or sent.
  if (text.ends_with(" R") || text.ends_with(" T")) {
    text.remove_suffix(2);
  }
  const auto time = parse_time(line.substr(1, time_end - 1));
  const auto frame = parse_frame(text);
  return time && frame ? std::optional{TimedFrame{.time = *time, .frame = *frame}} : std::nullopt;
}

}  // namespace zerometal
