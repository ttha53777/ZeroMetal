#pragma once

#include <iosfwd>
#include <map>
#include <optional>
#include <string>

#include "vehicle_config.hpp"
#include "zerometal/can_frame.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/ecu_id.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal::cli {

/// What can be learned about the vehicle from the frames on its bus.
class VehicleStatus {
 public:
  explicit VehicleStatus(VehicleConfig vehicle);

  void on_frame(const CanFrame& frame, TimePoint now);

  /// True if every ECU of the vehicle is operational, none has been silent for the heartbeat timeout, and no
  /// safe state was requested.
  [[nodiscard]] bool operational(TimePoint now) const;

  /// Also lists ECUs that were heard but are not part of the vehicle.
  void print(std::ostream& out, TimePoint now) const;

 private:
  [[nodiscard]] std::string name_of(EcuId id) const;

  struct LastHeartbeat {
    EcuState state;
    TimePoint time;
  };

  VehicleConfig vehicle_;
  std::map<EcuId, LastHeartbeat> heartbeats_;  // At most one entry per identifier, so at most 255.
  std::optional<SafeStateRequest> request_;
};

}  // namespace zerometal::cli
