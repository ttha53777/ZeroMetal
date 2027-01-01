#include "zerometal/value_monitor.hpp"

#include <stdexcept>

namespace zerometal {

ValueMonitor::ValueMonitor(Duration timeout, Duration max_step, TimePoint start)
    : timeout_{timeout}, observed_time_{start, max_step} {
  if (timeout <= Duration::zero() || max_step <= Duration::zero()) {
    throw std::invalid_argument{"ValueMonitor: timeout and max_step must be positive"};
  }
}

void ValueMonitor::on_value(std::uint8_t counter, TimePoint now) {
  const auto observed_now = observed_time_.advance(now);
  if (!last_change_ || last_change_->counter != counter) {
    last_change_ = {.counter = counter, .time = observed_now};
  }
}

bool ValueMonitor::is_fresh(TimePoint now) {
  const auto observed_now = observed_time_.advance(now);
  return last_change_ && observed_now - last_change_->time < timeout_;
}

}  // namespace zerometal
