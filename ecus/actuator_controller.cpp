#include "actuator_controller.hpp"

#include <algorithm>

#include "ecu_state.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal::ecus {

ActuatorController::ActuatorController(EcuId id, const ActuatorSpec& actuator,
                                       std::span<const EcuId> monitored, SafetyTimeouts timeouts,
                                       TimePoint start)
    : id_{id},
      actuator_{actuator},
      monitor_{monitored, timeouts, start},
      // Longer than for heartbeats, which show the loss of the sender first. This is for a sender that lives.
      demand_monitor_{2 * timeouts.heartbeat, timeouts.max_step, start} {}

void ActuatorController::on_frame(const CanFrame& frame, TimePoint now) {
  if (const auto heartbeat = decode_heartbeat(frame)) {
    monitor_.on_heartbeat(heartbeat->sender, now);
  } else if (decode_safe_state_request(frame)) {
    safe_state_requested_ = true;
  } else if (const auto value = decode_sensor_value(frame);
             value && value->sensor == actuator_.demand_sensor) {
    demand_monitor_.on_value(value->counter, now);
    demand_ = std::clamp(value->value, 0, full_demand);
    has_demand_ = true;
  }
}

EcuState ActuatorController::on_cycle(TimePoint now, Transport& transport) {
  const bool demand_is_fresh = demand_monitor_.is_fresh(now);
  safe_state_requested_ = safe_state_requested_ || (has_demand_ && !demand_is_fresh);
  const auto state = safe_state_requested_ ? EcuState::safe_state : to_ecu_state(monitor_.update(now));
  if (has_demand_) {
    auto demand = demand_;
    if (state == EcuState::safe_state) {
      demand = actuator_.safe_demand == 0 ? 0 : std::max(demand, actuator_.safe_demand);
    }
    // If the network is congested, the next cycle sends a newer one.
    static_cast<void>(transport.send(
        encode(ActuatorCommand{.ecu = id_, .force = actuator_.max_force * demand / full_demand})));
  }
  return state;
}

}  // namespace zerometal::ecus
