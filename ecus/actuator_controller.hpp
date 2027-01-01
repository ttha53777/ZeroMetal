#pragma once

#include <span>

#include "zerometal/controller.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace zerometal::ecus {

/// Common behaviour of the braking and propulsion ECUs: enter the safe state, permanently, when the
/// safety ECU requests it or a monitored ECU, normally the safety ECU, is lost. Does not model an actuator.
class ActuatorController final : public Controller {
 public:
  ActuatorController(std::span<const EcuId> monitored, SafetyTimeouts timeouts, TimePoint start);

  void on_frame(const CanFrame& frame, TimePoint now) override;
  EcuState on_cycle(TimePoint now, Transport& transport) override;

 private:
  SafetyStateMachine monitor_;
  bool safe_state_requested_ = false;
};

}  // namespace zerometal::ecus
