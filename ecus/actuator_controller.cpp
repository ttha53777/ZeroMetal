#include "actuator_controller.hpp"

#include <array>

#include "ecu_state.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal::ecus {

ActuatorController::ActuatorController(SafetyTimeouts timeouts, TimePoint start)
    : safety_ecu_monitor_{std::array{EcuId::safety}, timeouts, start} {}

void ActuatorController::on_frame(const CanFrame& frame, TimePoint now) {
  if (const auto heartbeat = decode_heartbeat(frame)) {
    safety_ecu_monitor_.on_heartbeat(heartbeat->sender, now);
  } else if (decode_safe_state_request(frame)) {
    safe_state_requested_ = true;
  }
}

EcuState ActuatorController::on_cycle(TimePoint now, Transport& /*transport*/) {
  const auto state = to_ecu_state(safety_ecu_monitor_.update(now));
  return safe_state_requested_ ? EcuState::safe_state : state;
}

}  // namespace zerometal::ecus
