#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "event.hpp"
#include "vehicle_config.hpp"
#include "zerometal/can_frame.hpp"
#include "zerometal/can_log.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal::cli {

/// Finds the events of a run that only appear on the bus: requests of the safety ECU, the states of ECUs that
/// do not report them, what the driver and the vehicle do, and the first frame that matches each pattern.
/// Ignores frames that only look like it, because the vehicle has no ECU that sends them. Available on Linux
/// only.
class BusWatcher {
 public:
  /// Throws std::system_error if the interface is unusable.
  BusWatcher(const std::string& interface, VehicleConfig vehicle, std::vector<CanFrame> patterns);

  /// Returns the events since the last call, or none once the interface has failed.
  [[nodiscard]] std::vector<Event> poll();

 private:
  void handle(const TimedFrame& entry, std::vector<Event>& events);
  void match(const TimedFrame& entry, std::vector<Event>& events);

  VehicleConfig vehicle_;
  std::vector<CanFrame> patterns_;  ///< Those that nothing has matched yet.
  std::uint64_t dropped_ = 0;       ///< As last reported.
  bool has_safety_;
  bool has_plant_;
  std::optional<SocketCanTransport> bus_;  ///< Empty once the interface has failed.
  std::optional<SafeStateRequest> last_request_;
  std::map<EcuId, EcuState> states_;  ///< As last heard, so at most one per ECU of the vehicle.
  VehicleMotion last_motion_{};
  std::optional<std::uint32_t> braked_at_;  ///< The distance at which the driver began to brake.
};

}  // namespace zerometal::cli
