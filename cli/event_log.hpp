#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "event.hpp"
#include "output_file.hpp"
#include "vehicle_config.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal::cli {

/// Writes the events of a run to a file, one JSON object per line. Listens to the bus for the requests of the
/// safety ECU, which only appear there. Available on Linux only.
class EventLog {
 public:
  /// Throws std::runtime_error if the file exists or cannot be created, and std::system_error if the
  /// interface is unusable.
  EventLog(const std::string& interface, std::string path, VehicleConfig vehicle);

  /// Writes events, and requests that arrived since the last call, in the order of their times. Throws
  /// std::runtime_error if the file cannot be written.
  void write(std::vector<Event> events);

  /// Describes what was written, for the user.
  [[nodiscard]] std::string summary() const;

 private:
  void add_requests(std::vector<Event>& events);

  VehicleConfig vehicle_;
  std::optional<SocketCanTransport> bus_;  ///< Empty once the interface has failed.
  OutputFile file_;
  std::optional<SafeStateRequest> last_request_;
  std::uint64_t written_ = 0;
};

}  // namespace zerometal::cli
