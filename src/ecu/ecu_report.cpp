#include "zerometal/ecu_report.hpp"

#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>

namespace zerometal {
namespace {

constexpr std::string_view state_prefix = "state ";
constexpr std::string_view fault_prefix = "fault ";
constexpr std::string_view missed_deadlines_prefix = "missed-deadlines ";
constexpr std::string_view timing_prefix = "timing ";
constexpr std::string_view forwarded_prefix = "forwarded ";

struct Formatter {
  std::string operator()(EcuState state) const { return std::string{state_prefix}.append(to_string(state)); }
  std::string operator()(const Fault& fault) const { return std::string{fault_prefix} + format_fault(fault); }
  std::string operator()(const MissedDeadlines& missed) const {
    return std::string{missed_deadlines_prefix} + std::to_string(missed.total);
  }
  std::string operator()(const CycleTiming& timing) const {
    std::string text = std::string{timing_prefix} + std::to_string(timing.cycles);
    for (const auto& summary : {timing.start_delay, timing.duration}) {
      for (const auto value : {summary.p50, summary.p99, summary.max}) {
        text += ' ' + std::to_string(value.count());
      }
    }
    return text;
  }
  std::string operator()(const ForwardedFrames& frames) const {
    return std::string{forwarded_prefix} + std::to_string(frames.from_ecu) + ' ' +
           std::to_string(frames.to_ecu) + ' ' + std::to_string(frames.lost) + ' ' +
           std::to_string(frames.unsupported);
  }
};

template <typename Number>
std::optional<Number> parse_number(std::string_view text) {
  Number number{};
  const auto* const end = text.data() + text.size();
  const auto [parsed_to, error] = std::from_chars(text.data(), end, number);
  return error == std::errc{} && parsed_to == end ? std::optional{number} : std::nullopt;
}

std::optional<EcuState> parse_state(std::string_view text) {
  for (const auto state : {EcuState::starting, EcuState::operational, EcuState::safe_state}) {
    if (text == to_string(state)) {
      return state;
    }
  }
  return std::nullopt;
}

/// Parses seven numbers separated by single spaces.
std::optional<CycleTiming> parse_timing(std::string_view text) {
  std::array<std::uint32_t, 6> values{};
  const auto cycles = parse_number<std::uint64_t>(text.substr(0, text.find(' ')));
  for (auto& value : values) {
    const auto space = text.find(' ');
    if (space == std::string_view::npos) {
      return std::nullopt;
    }
    text.remove_prefix(space + 1);
    const auto number = parse_number<std::uint32_t>(text.substr(0, text.find(' ')));
    if (!number) {
      return std::nullopt;
    }
    value = *number;
  }
  if (!cycles || text.find(' ') != std::string_view::npos) {
    return std::nullopt;
  }
  using std::chrono::microseconds;
  const auto [delay_p50, delay_p99, delay_max, duration_p50, duration_p99, duration_max] = values;
  return CycleTiming{.cycles = *cycles,
                     .start_delay = {.p50 = microseconds{delay_p50},
                                     .p99 = microseconds{delay_p99},
                                     .max = microseconds{delay_max}},
                     .duration = {.p50 = microseconds{duration_p50},
                                  .p99 = microseconds{duration_p99},
                                  .max = microseconds{duration_max}}};
}

/// Parses four numbers separated by single spaces.
std::optional<ForwardedFrames> parse_forwarded(std::string_view text) {
  std::array<std::uint64_t, 4> values{};
  for (std::size_t i = 0; i < values.size(); ++i) {
    const auto space = text.find(' ');
    const auto number = parse_number<std::uint64_t>(text.substr(0, space));
    const bool is_last = i + 1 == values.size();
    if (!number || is_last != (space == std::string_view::npos)) {
      return std::nullopt;
    }
    values.at(i) = *number;
    text.remove_prefix(is_last ? text.size() : space + 1);
  }
  const auto [from_ecu, to_ecu, lost, unsupported] = values;
  return ForwardedFrames{.from_ecu = from_ecu, .to_ecu = to_ecu, .lost = lost, .unsupported = unsupported};
}

/// Makes a report of a parsed value, if there is one.
template <typename Content>
std::optional<EcuReport> report_of(LogTime time, const std::optional<Content>& content) {
  return content ? std::optional{EcuReport{.time = time, .content = *content}} : std::nullopt;
}

}  // namespace

std::string format_report(const EcuReport& report) {
  return std::to_string(report.time.time_since_epoch().count()) + ' ' +
         std::visit(Formatter{}, report.content);
}

std::optional<EcuReport> parse_report(std::string_view text) {
  const auto time_end = text.find(' ');
  const auto microseconds = parse_number<std::chrono::microseconds::rep>(text.substr(0, time_end));
  if (!microseconds || time_end == std::string_view::npos) {
    return std::nullopt;
  }
  const LogTime time{std::chrono::microseconds{*microseconds}};
  const auto content = text.substr(time_end + 1);
  if (content.starts_with(state_prefix)) {
    return report_of(time, parse_state(content.substr(state_prefix.size())));
  }
  if (content.starts_with(fault_prefix)) {
    return report_of(time, parse_fault(content.substr(fault_prefix.size())));
  }
  if (content.starts_with(missed_deadlines_prefix)) {
    const auto total = parse_number<std::uint64_t>(content.substr(missed_deadlines_prefix.size()));
    return total ? std::optional{EcuReport{.time = time, .content = MissedDeadlines{*total}}} : std::nullopt;
  }
  if (content.starts_with(timing_prefix)) {
    return report_of(time, parse_timing(content.substr(timing_prefix.size())));
  }
  if (content.starts_with(forwarded_prefix)) {
    return report_of(time, parse_forwarded(content.substr(forwarded_prefix.size())));
  }
  return std::nullopt;
}

}  // namespace zerometal
