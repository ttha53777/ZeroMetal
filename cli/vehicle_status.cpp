#include "vehicle_status.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <iomanip>
#include <iterator>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace zerometal::cli {

VehicleStatus::VehicleStatus(VehicleConfig vehicle) : vehicle_{std::move(vehicle)} {}

std::string VehicleStatus::name_of(EcuId id) const {
  const auto ecu = std::ranges::find(vehicle_.ecus, id, &EcuConfig::id);
  return ecu != vehicle_.ecus.end() ? ecu->name : "ECU " + std::to_string(static_cast<unsigned int>(id));
}

void VehicleStatus::on_frame(const CanFrame& frame, TimePoint now) {
  if (const auto heartbeat = decode_heartbeat(frame)) {
    heartbeats_.insert_or_assign(heartbeat->sender, LastHeartbeat{.state = heartbeat->state, .time = now});
  } else if (const auto request = decode_safe_state_request(frame)) {
    request_ = request;
  }
}

bool VehicleStatus::operational(TimePoint now) const {
  return !request_ && std::ranges::all_of(vehicle_.ecus, [&](const EcuConfig& ecu) {
    const auto entry = heartbeats_.find(ecu.id);
    return entry != heartbeats_.end() && entry->second.state == EcuState::operational &&
           now - entry->second.time < vehicle_.timeouts.heartbeat;
  });
}

void VehicleStatus::print(std::ostream& out, TimePoint now) const {
  std::vector<EcuId> ids;
  std::ranges::transform(vehicle_.ecus, std::back_inserter(ids), &EcuConfig::id);
  for (const auto& [id, heartbeat] : heartbeats_) {
    if (std::ranges::find(vehicle_.ecus, id, &EcuConfig::id) == vehicle_.ecus.end()) {
      ids.push_back(id);
    }
  }
  std::size_t longest_name = 0;
  for (const auto id : ids) {
    longest_name = std::max(longest_name, name_of(id).size());
  }
  const int name_width = static_cast<int>(longest_name) + 2;
  constexpr int state_width = 13;
  out << std::left << std::setw(name_width) << "ECU" << std::setw(state_width) << "STATE"
      << "LAST HEARTBEAT\n";
  for (const auto id : ids) {
    out << std::setw(name_width) << name_of(id) << std::setw(state_width);
    const auto entry = heartbeats_.find(id);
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
