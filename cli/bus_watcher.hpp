#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "event.hpp"
#include "vehicle_config.hpp"
#include "zerometal/can_log.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal::cli {

/// Finds the events of a run that only appear on the bus: requests of the safety ECU, and what the driver and
/// the vehicle do. Available on Linux only.
class BusWatcher {
 public:
  /// Throws std::system_error if the interface is unusable.
  BusWatcher(const std::string& interface, VehicleConfig vehicle);

  /// Returns the events since the last call, or none once the interface has failed.
  [[nodiscard]] std::vector<Event> poll();

 private:
  void handle(const TimedFrame& entry, std::vector<Event>& events);

  VehicleConfig vehicle_;
  std::optional<SocketCanTransport> bus_;  ///< Empty once the interface has failed.
  std::optional<SafeStateRequest> last_request_;
  VehicleMotion last_motion_{};
  std::optional<std::uint32_t> braked_at_;  ///< The distance at which the driver began to brake.
};

}  // namespace zerometal::cli
