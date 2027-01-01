#include "vehicle_status.hpp"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <ostream>
#include <string>

#include "vehicle.hpp"

namespace zerometal::cli {
namespace {

std::string name_of(EcuId id) {
  for (const auto& ecu : ecus::vehicle) {
    if (ecu.id == id) {
      return std::string{ecu.name};
    }
  }
  return "ECU " + std::to_string(static_cast<unsigned int>(id));
}

}  // namespace

void VehicleStatus::on_frame(const CanFrame& frame, TimePoint now) {
  if (const auto heartbeat = decode_heartbeat(frame)) {
    heartbeats_.insert_or_assign(heartbeat->sender, LastHeartbeat{.state = heartbeat->state, .time = now});
  } else if (const auto request = decode_safe_state_request(frame)) {
    request_ = request;
  }
}

bool VehicleStatus::operational(TimePoint now) const {
  return !request_ && std::ranges::all_of(ecus::vehicle, [&](const ecus::VehicleEcu& ecu) {
    const auto entry = heartbeats_.find(ecu.id);
    return entry != heartbeats_.end() && entry->second.state == EcuState::operational &&
           now - entry->second.time < ecus::safety_timeouts.heartbeat;
  });
}

void VehicleStatus::print(std::ostream& out, TimePoint now) const {
  constexpr int name_width = 12;
  constexpr int state_width = 13;
  out << std::left << std::setw(name_width) << "ECU" << std::setw(state_width) << "STATE"
      << "LAST HEARTBEAT\n";
  for (const auto& ecu : ecus::vehicle) {
    out << std::setw(name_width) << ecu.name << std::setw(state_width);
    const auto entry = heartbeats_.find(ecu.id);
    if (entry == heartbeats_.end()) {
      out << "unknown" << "none heard\n";
      continue;
    }
    const auto& [state, time] = entry->second;
    out << to_string(state) << std::chrono::duration_cast<std::chrono::milliseconds>(now - time).count()
        << " ms ago\n";
  }
  if (request_) {
    out << "Safe state requested: " << name_of(request_->ecu)
        << (request_->kind == SafetyFaultKind::startup_timeout ? " startup timeout\n"
                                                               : " heartbeat timeout\n");
  }
}

}  // namespace zerometal::cli
