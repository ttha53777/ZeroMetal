#include "zerometal/safety_state_machine.hpp"

#include <algorithm>
#include <stdexcept>

namespace zerometal {

SafetyStateMachine::SafetyStateMachine(std::span<const EcuId> monitored, SafetyTimeouts timeouts,
                                       TimePoint start)
    : timeouts_{timeouts}, start_{start} {
  if (monitored.empty()) {
    throw std::invalid_argument{"SafetyStateMachine: no ECUs to monitor"};
  }
  if (timeouts.startup <= Duration::zero() || timeouts.heartbeat <= Duration::zero()) {
    throw std::invalid_argument{"SafetyStateMachine: timeouts must be positive"};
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
  if (update(now) == SafetyState::safe_state_requested) {
    return state_;
  }
  const auto peer = std::ranges::find(peers_, ecu, &Peer::ecu);
  if (peer == peers_.end()) {
    return state_;
  }
  peer->last_heartbeat = now;

  // An ECU that was heard but fell silent during startup does not count as alive.
  const auto is_alive = [&](const Peer& candidate) {
    return candidate.last_heartbeat && now - *candidate.last_heartbeat < timeouts_.heartbeat;
  };
  if (state_ == SafetyState::init && std::ranges::all_of(peers_, is_alive)) {
    state_ = SafetyState::nominal;
  }
  return state_;
}

SafetyState SafetyStateMachine::update(TimePoint now) {
  switch (state_) {
    case SafetyState::init:
      if (now - start_ >= timeouts_.startup) {
        request_safe_state(SafetyFault::Kind::startup_timeout, now);
      }
      break;
    case SafetyState::nominal:
      if (const auto& last = most_overdue().last_heartbeat; !last || now - *last >= timeouts_.heartbeat) {
        request_safe_state(SafetyFault::Kind::heartbeat_timeout, now);
      }
      break;
    case SafetyState::safe_state_requested:
      break;
  }
  return state_;
}

const SafetyStateMachine::Peer& SafetyStateMachine::most_overdue() const {
  // An empty optional orders before any time, so an ECU never heard from comes first.
  return *std::ranges::min_element(peers_, {}, &Peer::last_heartbeat);
}

void SafetyStateMachine::request_safe_state(SafetyFault::Kind kind, TimePoint now) {
  fault_ = SafetyFault{.kind = kind, .ecu = most_overdue().ecu, .detected_at = now};
  state_ = SafetyState::safe_state_requested;
}

}  // namespace zerometal
