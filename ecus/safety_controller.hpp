#pragma once

#include <span>

#include "zerometal/controller.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace zerometal::ecus {

/// Monitors the heartbeats of other ECUs and requests a safe state when one is lost.
class SafetyController final : public Controller {
 public:
  SafetyController(std::span<const EcuId> monitored, SafetyTimeouts timeouts, TimePoint start);

  void on_frame(const CanFrame& frame, TimePoint now) override;

  /// Once a fault is detected, sends the request in every cycle so that a lost frame or an ECU that
  /// starts late does not matter.
  EcuState on_cycle(TimePoint now, Transport& transport) override;

 private:
  SafetyStateMachine machine_;
};

}  // namespace zerometal::ecus
