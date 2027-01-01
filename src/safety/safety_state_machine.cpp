#include "zerometal/safety_state_machine.hpp"

#include <algorithm>
#include <stdexcept>

namespace zerometal {

SafetyStateMachine::SafetyStateMachine(std::span<const EcuId> monitored, SafetyTimeouts timeouts,
                                       TimePoint start)
    : timeouts_{timeouts}, start_{start}, observed_time_{start, timeouts.max_step} {
  if (monitored.empty()) {
    throw std::invalid_argument{"SafetyStateMachine: no ECUs to monitor"};
  }
  if (timeouts.startup <= Duration::zero() || timeouts.heartbeat <= Duration::zero() ||
      timeouts.max_step <= Duration::zero()) {
    throw std::invalid_argument{"SafetyStateMachine: timeouts and max_step must be positive"};
  }
  peers_.reserve(monitored.size());
  for (const auto ecu : monitored) {
    if (std::ranges::find(peers_, ecu, &Peer::ecu) != peers_.end()) {
      throw std::invalid_argument{"SafetyStateMachine: duplicate ECU"};
    }
    peers_.push_back({.ecu = ecu, .last_heartbeat = std::nullopt});
  }
}

SafetyState SafetyStateMachine::on_heartbeat(EcuId ecu, TimePoint now) {
  const auto observed_now = observed_time_.advance(now);
  apply_timeouts(observed_now, now);
  if (state_ == SafetyState::safe_state_requested) {
    return state_;
  }
  const auto peer = std::ranges::find(peers_, ecu, &Peer::ecu);
  if (peer == peers_.end()) {
    return state_;
  }
  peer->last_heartbeat = observed_now;

  // An ECU that was heard but fell silent during startup does not count as alive.
  const auto is_alive = [&](const Peer& candidate) {
    return candidate.last_heartbeat && observed_now - *candidate.last_heartbeat < timeouts_.heartbeat;
  };
  if (state_ == SafetyState::init && std::ranges::all_of(peers_, is_alive)) {
    state_ = SafetyState::nominal;
  }
  return state_;
}

SafetyState SafetyStateMachine::update(TimePoint now) {
  apply_timeouts(observed_time_.advance(now), now);
  return state_;
}

void SafetyStateMachine::apply_timeouts(TimePoint observed_now, TimePoint now) {
  switch (state_) {
    case SafetyState::init:
      if (observed_now - start_ >= timeouts_.startup) {
        request_safe_state(SafetyFaultKind::startup_timeout, now);
      }
      break;
    case SafetyState::nominal:
      if (const auto& last = most_overdue().last_heartbeat;
          !last || observed_now - *last >= timeouts_.heartbeat) {
        request_safe_state(SafetyFaultKind::heartbeat_timeout, now);
      }
      break;
    case SafetyState::safe_state_requested:
      break;
  }
}

const SafetyStateMachine::Peer& SafetyStateMachine::most_overdue() const {
  // An empty optional orders before any time, so an ECU never heard from comes first.
  return *std::ranges::min_element(peers_, {}, &Peer::last_heartbeat);
}

void SafetyStateMachine::request_safe_state(SafetyFaultKind kind, TimePoint now) {
  fault_ = SafetyFault{.kind = kind, .ecu = most_overdue().ecu, .detected_at = now};
  state_ = SafetyState::safe_state_requested;
}

}  // namespace zerometal
