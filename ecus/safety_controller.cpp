#include "safety_controller.hpp"

#include "ecu_state.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal::ecus {

SafetyController::SafetyController(std::span<const EcuId> monitored, SafetyTimeouts timeouts, TimePoint start)
    : machine_{monitored, timeouts, start} {}

void SafetyController::on_frame(const CanFrame& frame, TimePoint now) {
  if (const auto heartbeat = decode_heartbeat(frame)) {
    machine_.on_heartbeat(heartbeat->sender, now);
  }
}

EcuState SafetyController::on_cycle(TimePoint now, Transport& transport) {
  const auto state = machine_.update(now);
  if (const auto& fault = machine_.fault()) {
    // If the network is congested, the next cycle tries again.
    static_cast<void>(transport.send(encode(SafeStateRequest{.kind = fault->kind, .ecu = fault->ecu})));
  }
  return to_ecu_state(state);
}

}  // namespace zerometal::ecus
