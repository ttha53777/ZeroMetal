#pragma once

#include <cstdint>
#include <map>

#include "zerometal/clock.hpp"
#include "zerometal/ecu_id.hpp"

namespace zerometal::ecus {

/// The motion of a vehicle in a straight line on a level road, as one mass. Forces build up with a delay, and
/// air and rolling resistance slow the vehicle down. Tyres never slip. Not validated against a real vehicle.
class VehicleModel {
 public:
  explicit VehicleModel(double speed) : speed_{speed} {}

  /// Sets the force that the actuator of an ECU is to reach, in newtons. A negative one is that of a brake:
  /// it slows the vehicle down but does not move it backwards.
  void command(EcuId ecu, std::int32_t force) { actuators_[ecu].commanded = force; }

  void advance(Duration duration);

  [[nodiscard]] double speed() const noexcept { return speed_; }        ///< In metres per second.
  [[nodiscard]] double distance() const noexcept { return distance_; }  ///< In metres, since the start.

  /// The force that holds the current speed, in newtons.
  [[nodiscard]] double resistance() const noexcept;

 private:
  struct Actuator {
    double commanded = 0;
    double applied = 0;
  };

  void step(double seconds);

  double speed_;
  double distance_ = 0;
  std::map<EcuId, Actuator> actuators_;  // At most one for each of the 255 identifiers.
};

}  // namespace zerometal::ecus
