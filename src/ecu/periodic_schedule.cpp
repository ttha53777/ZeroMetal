#include "zerometal/periodic_schedule.hpp"

#include <stdexcept>

namespace zerometal {

PeriodicSchedule::PeriodicSchedule(TimePoint start, Duration period) : cycle_start_{start}, period_{period} {
  if (period <= Duration::zero()) {
    throw std::invalid_argument{"PeriodicSchedule: period must be positive"};
  }
}

TimePoint PeriodicSchedule::next(TimePoint now) noexcept {
  cycle_start_ += period_;
  if (now > cycle_start_) {
    const auto skipped = (now - cycle_start_) / period_;
    cycle_start_ += skipped * period_;
    missed_deadlines_ += static_cast<std::uint64_t>(skipped) + 1;
  }
  return cycle_start_;
}

}  // namespace zerometal
