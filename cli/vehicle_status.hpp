#pragma once

#include <iosfwd>
#include <map>
#include <optional>

#include "zerometal/can_frame.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/ecu_id.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal::cli {

/// What can be learned about the vehicle from the frames on its bus.
class VehicleStatus {
 public:
  void on_frame(const CanFrame& frame, TimePoint now);

  /// True if every ECU is operational, none has been silent for the heartbeat timeout, and no safe
  /// state was requested.
  [[nodiscard]] bool operational(TimePoint now) const;

  void print(std::ostream& out, TimePoint now) const;

 private:
  struct LastHeartbeat {
    EcuState state;
    TimePoint time;
  };

  std::map<EcuId, LastHeartbeat> heartbeats_;  // At most one entry per identifier, so at most 255.
  std::optional<SafeStateRequest> request_;
};

}  // namespace zerometal::cli
