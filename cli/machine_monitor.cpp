#include "machine_monitor.hpp"

#include <chrono>
#include <utility>

namespace zerometal::cli {

ClockReading read_clocks() {
  constexpr std::chrono::milliseconds longest{1};
  const TimePoint before = std::chrono::steady_clock::now();
  const auto system = log_time_now();
  const bool interrupted = std::chrono::steady_clock::now() - before > longest;
  return {.steady = before, .system = interrupted ? std::nullopt : std::optional{system}};
}

std::vector<Event> MachineMonitor::step(const ClockReading& now, Duration expected) {
  constexpr std::chrono::milliseconds longest_delay{50};
  // Above the error of read_clocks(), and above what a gradual correction changes even in a long stall.
  constexpr std::chrono::milliseconds largest_change{3};

  std::vector<Event> events;
  const auto time = now.system.value_or(log_time_now());
  const auto delay = now.steady - std::exchange(last_, now.steady) - expected;
  if (delay > longest_delay) {
    events.push_back({.time = time, .ecu = {}, .content = MachineStalled{delay}});
  }
  if (now.system && reference_) {
    const auto change = (*now.system - reference_->system) - (now.steady - reference_->steady);
    if (std::chrono::abs(change) > largest_change) {
      events.push_back({.time = time, .ecu = {}, .content = ClockChanged{change}});
    }
  }
  keep(now);
  return events;
}

void MachineMonitor::keep(const ClockReading& reading) {
  if (reading.system) {
    reference_ = Moment{.steady = reading.steady, .system = *reading.system};
  }
}

}  // namespace zerometal::cli
