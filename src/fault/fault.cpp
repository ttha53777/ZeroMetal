#include "zerometal/fault.hpp"

#include <algorithm>
#include <array>
#include <charconv>

#include "zerometal/duration.hpp"

namespace zerometal {
namespace {

struct KindName {
  FaultKind kind;
  std::string_view name;
};

constexpr std::array kind_names{KindName{.kind = FaultKind::crash, .name = "crash"},
                                KindName{.kind = FaultKind::mute, .name = "mute"},
                                KindName{.kind = FaultKind::freeze, .name = "freeze"},
                                KindName{.kind = FaultKind::drop, .name = "drop"},
                                KindName{.kind = FaultKind::malform, .name = "malform"},
                                KindName{.kind = FaultKind::delay, .name = "delay"},
                                KindName{.kind = FaultKind::overrun, .name = "overrun"}};

/// Parses `1%` to `100%`.
std::optional<std::uint32_t> parse_percent(std::string_view text) {
  if (!text.ends_with('%')) {
    return std::nullopt;
  }
  text.remove_suffix(1);
  std::uint32_t percent = 0;
  const auto* const end = text.data() + text.size();
  const auto [parsed_to, error] = std::from_chars(text.data(), end, percent);
  if (error != std::errc{} || parsed_to != end || percent < 1 || percent > 100) {
    return std::nullopt;
  }
  return percent;
}

}  // namespace

std::optional<Fault> parse_fault(std::string_view text) {
  const auto at = text.find('@');
  if (at == std::string_view::npos) {
    return std::nullopt;
  }
  const auto timing = text.substr(at + 1);
  const auto equals = timing.find('=');
  const bool has_value = equals != std::string_view::npos;
  const auto value = has_value ? timing.substr(equals + 1) : std::string_view{};
  const auto time = parse_duration(timing.substr(0, equals));

  for (const auto& [kind, name] : kind_names) {
    if (name != text.substr(0, at) || !time) {
      continue;
    }
    if (kind == FaultKind::crash || kind == FaultKind::mute || kind == FaultKind::freeze) {
      return has_value ? std::nullopt : std::optional{Fault{.kind = kind, .time = *time}};
    }
    if (kind == FaultKind::delay || kind == FaultKind::overrun) {
      const auto delay = parse_duration(value);
      return delay ? std::optional{Fault{.kind = kind, .time = *time, .delay = *delay}} : std::nullopt;
    }
    const auto percent = parse_percent(value);
    return percent ? std::optional{Fault{.kind = kind, .time = *time, .percent = *percent}} : std::nullopt;
  }
  return std::nullopt;
}

std::optional<Fault> parse_fault_without_time(std::string_view text) {
  if (text.find('@') != std::string_view::npos) {
    return std::nullopt;
  }
  const auto kind_end = std::min(text.find('='), text.size());
  return parse_fault(std::string{text.substr(0, kind_end)}.append("@1s").append(text.substr(kind_end)));
}

std::string format_fault(const Fault& fault) {
  std::string text{std::ranges::find(kind_names, fault.kind, &KindName::kind)->name};
  text += "@" + format_duration(fault.time);
  if (fault.kind == FaultKind::drop || fault.kind == FaultKind::malform) {
    text += "=" + std::to_string(fault.percent) + "%";
  } else if (fault.kind == FaultKind::delay || fault.kind == FaultKind::overrun) {
    text += "=" + format_duration(fault.delay);
  }
  return text;
}

}  // namespace zerometal
