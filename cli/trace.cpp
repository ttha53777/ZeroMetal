#include "trace.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <sstream>

#include "cli.hpp"
#include "vehicle.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal::cli {
namespace {

std::string describe_data(const CanFrame& frame) {
  std::ostringstream text;
  text << std::hex << std::uppercase << std::setfill('0') << "data";
  for (const auto byte : frame.data()) {
    text << ' ' << std::setw(2) << std::to_integer<unsigned int>(byte);
  }
  return frame.data().empty() ? "no data" : text.str();
}

/// The name of whoever sent the frame, or its identifier if that is not known.
std::string source_of(const CanFrame& frame, const VehicleConfig& vehicle) {
  if (const auto heartbeat = decode_heartbeat(frame)) {
    return name_of(heartbeat->sender, vehicle);
  }
  if (decode_safe_state_request(frame)) {
    const auto safety = std::ranges::find(vehicle.ecus, ecus::safety_controller, &EcuConfig::controller);
    return safety == vehicle.ecus.end() ? std::string{ecus::safety_controller} : safety->name;
  }
  if (const auto value = decode_sensor_value(frame)) {
    return "sensor " + std::to_string(value->sensor);
  }
  if (const auto command = decode_actuator_command(frame)) {
    return name_of(command->ecu, vehicle);
  }
  if (decode_vehicle_motion(frame)) {
    return "vehicle";
  }
  std::ostringstream id;
  id << "0x" << std::hex << std::uppercase << std::setfill('0') << std::setw(3) << frame.id();
  return id.str();
}

}  // namespace

std::string describe_frame(const CanFrame& frame, const VehicleConfig& vehicle) {
  constexpr std::size_t min_width = 10;  // That of "sensor 255".
  std::size_t width = min_width;
  for (const auto& ecu : vehicle.ecus) {
    width = std::max(width, ecu.name.size());
  }
  std::ostringstream text;
  text << std::left << std::setw(static_cast<int>(width)) << source_of(frame, vehicle) << "  ";
  if (const auto heartbeat = decode_heartbeat(frame)) {
    text << "heartbeat " << static_cast<unsigned int>(heartbeat->sequence) << ", "
         << to_string(heartbeat->state);
  } else if (const auto request = decode_safe_state_request(frame)) {
    text << "safe-state request, " << name_of(request->ecu, vehicle) << ' ' << to_string(request->kind);
  } else if (const auto value = decode_sensor_value(frame)) {
    text << "value " << value->value << ", counter " << static_cast<unsigned int>(value->counter);
  } else if (const auto command = decode_actuator_command(frame)) {
    text << "force " << command->force << " N";
  } else if (const auto motion = decode_vehicle_motion(frame)) {
    constexpr double thousand = 1000;
    constexpr double ten = 10;
    text << std::fixed << std::setprecision(3) << motion->speed / thousand << " m/s, "
         << motion->distance / thousand << " m, brake demand " << std::setprecision(1)
         << motion->brake_demand / ten << '%';
  } else {
    text << describe_data(frame);
  }
  return text.str();
}

void TracePrinter::print(const TimedFrame& entry) {
  if (!start_) {
    start_ = entry.time;
  }
  constexpr int width = 12;
  constexpr int decimals = 6;
  const std::chrono::duration<double> elapsed = entry.time - *start_;
  *out_ << std::right << std::fixed << std::setprecision(decimals) << std::setw(width) << elapsed.count()
        << "  " << describe_frame(entry.frame, *vehicle_) << '\n';
}

int trace_recording(const BootOptions& options, std::ostream& out, std::ostream& err) {
  std::ifstream file{options.recording};
  TracePrinter printer{options.vehicle, out};
  std::string line;
  std::uint64_t number = 0;
  while (std::getline(file, line)) {
    ++number;
    const auto entry = parse_log_line(line);
    if (!entry) {
      err << "zerometal: " << options.recording << ": line " << number
          << " is not a standard CAN frame in the log format of candump\n";
      return exit_failure;
    }
    printer.print(*entry);
  }
  // Opening a directory can succeed; either way, no line was read.
  if (number == 0) {
    err << "zerometal: " << options.recording << ": cannot be read or is empty\n";
    return exit_failure;
  }
  return exit_success;
}

}  // namespace zerometal::cli
