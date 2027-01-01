#pragma once

#include <cstdint>
#include <map>
#include <span>

#include "vehicle_model.hpp"
#include "zerometal/controller.hpp"
#include "zerometal/observed_time.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace zerometal::ecus {

/// Simulates what surrounds the other ECUs: the motion of the vehicle and a driver, who holds a speed and
/// then brakes; see driving.hpp. Sends the demands of the driver over the network, as the electronics of the
/// pedals would. Takes the forces of the actuators from, and sends the motion as, physical signals.
///
/// Like any ECU it sends heartbeats, but its state never becomes the safe state, as the world has none.
class PlantController final : public Controller {
 public:
  PlantController(std::span<const EcuId> monitored, SafetyTimeouts timeouts, TimePoint start);

  void on_frame(const CanFrame& frame, TimePoint now) override;
  EcuState on_cycle(TimePoint now, Transport& transport) override;

 private:
  /// Forces end if the ECU that commands them is silent, as those of a valve or a motor without power.
  void release_silent_actuators(TimePoint observed_now);

  ObservedTime observed_time_;
  TimePoint start_;
  TimePoint last_cycle_;
  VehicleModel vehicle_;
  std::map<EcuId, TimePoint> last_commands_;  // In observed time.
  std::uint8_t counter_ = 0;
};

}  // namespace zerometal::ecus
