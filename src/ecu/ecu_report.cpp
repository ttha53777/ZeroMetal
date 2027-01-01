#include "zerometal/ecu_report.hpp"

#include <charconv>
#include <chrono>

namespace zerometal {
namespace {

constexpr std::string_view state_prefix = "state ";
constexpr std::string_view fault_prefix = "fault ";
constexpr std::string_view missed_deadlines_prefix = "missed-deadlines ";

struct Formatter {
  std::string operator()(EcuState state) const { return std::string{state_prefix}.append(to_string(state)); }
  std::string operator()(const Fault& fault) const { return std::string{fault_prefix} + format_fault(fault); }
  std::string operator()(const MissedDeadlines& missed) const {
    return std::string{missed_deadlines_prefix} + std::to_string(missed.total);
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
  return std::nullopt;
}

}  // namespace zerometal
