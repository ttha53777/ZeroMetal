#pragma once

#include <iosfwd>
#include <optional>
#include <string>

#include "boot_options.hpp"
#include "vehicle_config.hpp"
#include "zerometal/can_log.hpp"

namespace zerometal::cli {

/// Describes what a frame means in a vehicle, without its time.
[[nodiscard]] std::string describe_frame(const CanFrame& frame, const VehicleConfig& vehicle);

/// Prints frames one per line, with the time since the first.
class TracePrinter {
 public:
  TracePrinter(const VehicleConfig& vehicle, std::ostream& out) : vehicle_{&vehicle}, out_{&out} {}

  void print(const TimedFrame& entry);

 private:
  const VehicleConfig* vehicle_;
  std::ostream* out_;
  std::optional<LogTime> start_;
};

/// Prints the frames of a recording. Returns exit_failure if it cannot be read or a line is not valid.
[[nodiscard]] int trace_recording(const BootOptions& options, std::ostream& out, std::ostream& err);

/// Prints the frames on the interface until SIGINT, SIGTERM or the duration. Available on Linux only.
[[nodiscard]] int trace_bus(const BootOptions& options, std::ostream& out, std::ostream& err);

}  // namespace zerometal::cli
