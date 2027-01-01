#include "zerometal/ecu_report.hpp"

#include <charconv>

namespace zerometal {
namespace {

constexpr std::string_view prefix = "missed-deadlines ";

}  // namespace

std::string format_report(const EcuReport& report) {
  return std::string{prefix} + std::to_string(report.missed_deadlines);
}

std::optional<EcuReport> parse_report(std::string_view text) {
  if (!text.starts_with(prefix)) {
    return std::nullopt;
  }
  const auto number = text.substr(prefix.size());
  const auto* const end = number.data() + number.size();
  EcuReport report{};
  const auto [parsed_to, error] = std::from_chars(number.data(), end, report.missed_deadlines);
  return error == std::errc{} && parsed_to == end ? std::optional{report} : std::nullopt;
}

}  // namespace zerometal
