#pragma once

#include <cstdint>
#include <span>

#include "driving.hpp"
#include "zerometal/controller.hpp"
#include "zerometal/safety_state_machine.hpp"
#include "zerometal/value_monitor.hpp"

namespace zerometal::ecus {

/// What the actuator of an ECU does.
struct ActuatorSpec {
  std::uint8_t demand_sensor;  ///< The SensorValue that says how much force the driver wants.
  std::int32_t max_force;      ///< The force at full_demand, in newtons.
  std::int32_t safe_demand;  ///< In the safe state the demand counts as at least this, or as zero if this is.
};

/// In the safe state, brakes bring the vehicle to a stop, and harder if the driver wants that.
inline constexpr ActuatorSpec brake{
    .demand_sensor = brake_demand_sensor, .max_force = max_brake_force, .safe_demand = full_demand / 2};
/// In the safe state, the motor does nothing.
inline constexpr ActuatorSpec motor{
    .demand_sensor = motor_demand_sensor, .max_force = max_motor_force, .safe_demand = 0};

/// Common behaviour of the braking and propulsion ECUs: command the force that the driver demands. Enter the
/// safe state, permanently, when the safety ECU requests it, a monitored ECU, normally the safety ECU, is
/// lost, or the demand becomes stale.
///
/// Commands nothing until there is a demand, as in a vehicle without a plant.
class ActuatorController final : public Controller {
 public:
  ActuatorController(EcuId id, const ActuatorSpec& actuator, std::span<const EcuId> monitored,
                     SafetyTimeouts timeouts, TimePoint start);

  void on_frame(const CanFrame& frame, TimePoint now) override;
  EcuState on_cycle(TimePoint now, Transport& transport) override;

 private:
  EcuId id_;
  ActuatorSpec actuator_;
  SafetyStateMachine monitor_;
  ValueMonitor demand_monitor_;
  std::int32_t demand_ = 0;
  bool has_demand_ = false;
  bool safe_state_requested_ = false;  ///< By the safety ECU or because the demand was lost.
};

}  // namespace zerometal::ecus
