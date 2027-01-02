#include "checks.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <iomanip>
#include <sstream>
#include <utility>
#include <variant>

#include "vehicle.hpp"
#include "zerometal/can_log.hpp"
#include "zerometal/duration.hpp"

namespace zerometal::cli {
namespace {

constexpr std::size_t decimals = 3;

/// Parses a number of at most `max_digits` digits and nothing else.
std::optional<std::uint32_t> parse_digits(std::string_view text, std::size_t max_digits) {
  if (text.empty() || text.size() > max_digits ||
      text.find_first_not_of("0123456789") != std::string_view::npos) {
    return std::nullopt;
  }
  std::uint32_t value = 0;
  std::from_chars(text.data(), text.data() + text.size(), value);
  return value;
}

/// Parses metres such as `15m` or `12.5m` into millimetres, which must not be zero.
std::optional<std::uint32_t> parse_distance(std::string_view text) {
  constexpr std::size_t max_whole_digits = 6;  // Keeps the result within 32 bits.
  constexpr std::uint32_t millimetres_per_metre = 1000;
  if (!text.ends_with('m')) {
    return std::nullopt;
  }
  text.remove_suffix(1);
  const auto point = text.find('.');
  const auto whole = parse_digits(text.substr(0, point), max_whole_digits);
  std::optional<std::uint32_t> fraction = 0;
  if (point != std::string_view::npos) {
    std::string digits{text.substr(point + 1)};
    if (digits.empty()) {
      return std::nullopt;
    }
    digits.resize(std::max(digits.size(), decimals), '0');
    fraction = parse_digits(digits, decimals);
  }
  if (!whole || !fraction || (*whole == 0 && *fraction == 0)) {
    return std::nullopt;
  }
  return *whole * millimetres_per_metre + *fraction;
}

/// Writes thousandths exactly, so that a limit missed by little does not look as if it was met.
std::string format_thousandths(std::int64_t value, std::string_view unit) {
  constexpr std::int64_t thousand = 1000;
  std::ostringstream text;
  text << value / thousand << '.' << std::setfill('0') << std::setw(static_cast<int>(decimals))
       << value % thousand << ' ' << unit;
  return text.str();
}

void keep_earliest(std::optional<LogTime>& earliest, LogTime time) {
  earliest = std::min(earliest.value_or(time), time);
}

/// Parses an identifier, such as `081`, or one with the first bytes of the data, such as `081#3081`.
std::optional<CanFrame> parse_pattern(std::string_view text) {
  if (text.ends_with('#')) {
    return std::nullopt;  // Could be meant as a frame without data, which a pattern cannot express.
  }
  const bool has_data = text.find('#') != std::string_view::npos;
  return parse_frame(has_data ? std::string{text} : std::string{text} + "#");
}

std::string format_milliseconds(std::chrono::microseconds time) {
  return format_thousandths(time.count(), "ms");
}

}  // namespace

bool is_about_states(CheckKind kind) {
  return kind == CheckKind::safe_state_within || kind == CheckKind::stays_operational;
}

bool is_about_frames(CheckKind kind) {
  return kind == CheckKind::frame_within || kind == CheckKind::no_frame;
}

bool matches(const CanFrame& frame, const CanFrame& pattern) {
  const auto data = frame.data();
  const auto start = pattern.data();
  return frame.id() == pattern.id() && data.size() >= start.size() &&
         std::ranges::equal(data.first(start.size()), start);
}

std::string format_pattern(const CanFrame& pattern) {
  auto text = format_frame(pattern);
  if (pattern.data().empty()) {
    text.pop_back();
  }
  return text;
}

std::optional<Check> parse_check(std::string_view text) {
  const auto equals = text.find('=');
  const auto name = text.substr(0, equals);
  if (equals == std::string_view::npos) {
    return name == "stays-operational"
               ? std::optional{Check{.text = std::string{text}, .kind = CheckKind::stays_operational}}
               : std::nullopt;
  }
  const auto limit = text.substr(equals + 1);
  if (name == "safe-state-within") {
    if (const auto time = parse_duration(limit)) {
      return Check{.text = std::string{text}, .kind = CheckKind::safe_state_within, .time = *time};
    }
  } else if (name == "stops-within") {
    if (const auto distance = parse_distance(limit)) {
      return Check{.text = std::string{text}, .kind = CheckKind::stops_within, .distance = *distance};
    }
  } else if (name == "no-frame") {
    if (const auto pattern = parse_pattern(limit)) {
      return Check{.text = std::string{text}, .kind = CheckKind::no_frame, .pattern = *pattern};
    }
  } else if (name == "frame-within") {
    const auto at = std::min(limit.find('@'), limit.size());
    const auto pattern = parse_pattern(limit.substr(0, at));
    const auto time = parse_duration(limit.substr(std::min(at + 1, limit.size())));
    if (pattern && time) {
      return Check{
          .text = std::string{text}, .kind = CheckKind::frame_within, .time = *time, .pattern = *pattern};
    }
  }
  return std::nullopt;
}

CheckMonitor::CheckMonitor(const VehicleConfig& vehicle) {
  ecus_.reserve(vehicle.ecus.size());
  for (const auto& ecu : vehicle.ecus) {
    ecus_.push_back({.name = ecu.name,
                     .has_safe_state = ecu.controller != ecus::plant_controller,
                     .operational = {},
                     .safe_state = {},
                     .ended = {}});
  }
}

void CheckMonitor::observe(const Event& event) {
  const auto* const fault = std::get_if<Fault>(&event.content);
  if (fault != nullptr) {
    keep_earliest(first_fault_, event.time);
  }
  if (const auto* const stop = std::get_if<VehicleStopped>(&event.content)) {
    stop_ = stop_.value_or(*stop);
    return;
  }
  if (const auto* const match = std::get_if<FrameMatched>(&event.content)) {
    matches_.push_back({.pattern = match->pattern, .frame = match->frame, .time = event.time});
    return;
  }
  if (const auto* const missed = std::get_if<FramesMissed>(&event.content)) {
    missed_frames_ += missed->count;
    return;
  }
  stalled_ = stalled_ || std::holds_alternative<MachineStalled>(event.content);
  clock_changed_ = clock_changed_ || std::holds_alternative<ClockChanged>(event.content);
  const auto ecu = std::ranges::find(ecus_, event.ecu, &Ecu::name);
  if (ecu == ecus_.end()) {
    return;
  }
  // The exit that follows a crash is only noticed some time later.
  if (std::holds_alternative<ExitStatus>(event.content) ||
      (fault != nullptr && fault->kind == FaultKind::crash)) {
    keep_earliest(ecu->ended, event.time);
  } else if (const auto* const state = std::get_if<EcuState>(&event.content)) {
    if (*state == EcuState::operational) {
      keep_earliest(ecu->operational, event.time);
    } else if (*state == EcuState::safe_state) {
      keep_earliest(ecu->safe_state, event.time);
    }
  }
}

CheckResult CheckMonitor::evaluate(const Check& check) const {
  auto result = measure(check);
  const bool compares_times =
      check.kind == CheckKind::safe_state_within || check.kind == CheckKind::frame_within;
  if (clock_changed_ && compares_times) {
    result.passed = false;
    result.inconclusive = true;
    result.detail += ", but the clock of this machine was set during the run";
  } else if (stalled_ && !result.passed) {
    result.inconclusive = true;
    result.detail += ", but this machine stalled during the run";
  }
  return result;
}

CheckResult CheckMonitor::measure(const Check& check) const {
  if (is_about_frames(check.kind) && missed_frames_ > 0) {
    return {.passed = false,
            .detail = "not known, as boot missed " + std::to_string(missed_frames_) + " frames on the bus"};
  }
  switch (check.kind) {
    case CheckKind::safe_state_within:
      return reaches_safe_state(check.time);
    case CheckKind::stops_within:
      return stops(check.distance);
    case CheckKind::stays_operational:
      return stays_operational();
    case CheckKind::frame_within:
      return frame_appears(check);
    case CheckKind::no_frame:
      return frame_is_absent(check);
  }
  return {.passed = false, .detail = "unknown check"};
}

CheckResult CheckMonitor::reaches_safe_state(Duration limit) const {
  if (!first_fault_) {
    return {.passed = false, .detail = "no fault was injected"};
  }
  std::optional<std::pair<LogTime, std::string>> last;
  for (const auto& ecu : ecus_) {
    // One that ended in time, such as by a crash, has nothing left to control.
    const bool gone = !ecu.safe_state && ecu.ended && *ecu.ended - *first_fault_ <= limit;
    if (!ecu.has_safe_state || gone) {
      continue;
    }
    if (!ecu.safe_state) {
      return {.passed = false, .detail = ecu.name + " did not enter it"};
    }
    if (*ecu.safe_state < *first_fault_) {
      return {.passed = false, .detail = ecu.name + " entered it before the first fault"};
    }
    if (!last || *ecu.safe_state > last->first) {
      last.emplace(*ecu.safe_state, ecu.name);
    }
  }
  if (!last) {
    return {.passed = false, .detail = "no ECU was left to enter it"};
  }
  const auto time = last->first - *first_fault_;
  return {.passed = time <= limit,
          .detail = last->second + " was the last to enter it, " + format_milliseconds(time) +
                    " after the first fault"};
}

const CheckMonitor::Match* CheckMonitor::find_match(const CanFrame& pattern) const {
  const auto match = std::ranges::find(matches_, pattern, &Match::pattern);
  return match == matches_.end() ? nullptr : &*match;
}

CheckResult CheckMonitor::frame_appears(const Check& check) const {
  if (!first_fault_) {
    return {.passed = false, .detail = "no fault was injected"};
  }
  const auto* const match = find_match(check.pattern);
  if (match == nullptr) {
    return {.passed = false, .detail = "no such frame appeared"};
  }
  const auto frame = format_frame(match->frame);
  if (match->time < *first_fault_) {
    return {.passed = false, .detail = frame + " appeared before the first fault"};
  }
  const auto time = match->time - *first_fault_;
  return {.passed = time <= check.time,
          .detail = frame + " appeared " + format_milliseconds(time) + " after the first fault"};
}

CheckResult CheckMonitor::frame_is_absent(const Check& check) const {
  const auto* const match = find_match(check.pattern);
  if (match == nullptr) {
    return {.passed = true, .detail = "no such frame appeared"};
  }
  return {.passed = false, .detail = format_frame(match->frame) + " appeared"};
}

CheckResult CheckMonitor::stops(std::uint32_t limit) const {
  if (!stop_) {
    return {.passed = false, .detail = "the vehicle did not stop"};
  }
  if (!stop_->braking_distance) {
    return {.passed = true, .detail = "the vehicle stopped before the driver braked"};
  }
  return {.passed = *stop_->braking_distance <= limit,
          .detail = "the vehicle stopped " + format_thousandths(*stop_->braking_distance, "m") +
                    " after the driver braked"};
}

CheckResult CheckMonitor::stays_operational() const {
  for (const auto& ecu : ecus_) {
    if (ecu.safe_state) {
      return {.passed = false, .detail = ecu.name + " entered its safe state"};
    }
    if (ecu.ended) {
      return {.passed = false, .detail = ecu.name + " ended"};
    }
    if (!ecu.operational) {
      return {.passed = false, .detail = ecu.name + " did not become operational"};
    }
  }
  return {.passed = true, .detail = "every ECU did"};
}

}  // namespace zerometal::cli
