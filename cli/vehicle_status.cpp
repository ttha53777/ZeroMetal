#include "vehicle_status.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <iomanip>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace zerometal::cli {

VehicleStatus::VehicleStatus(VehicleConfig vehicle) : vehicle_{std::move(vehicle)} {}

void VehicleStatus::on_frame(const CanFrame& frame, TimePoint now) {
  if (const auto heartbeat = decode_heartbeat(frame)) {
    heartbeats_.insert_or_assign(heartbeat->sender, LastHeartbeat{.state = heartbeat->state, .time = now});
  } else if (const auto request = decode_safe_state_request(frame)) {
    request_ = request;
  }
}

bool VehicleStatus::operational(TimePoint now) const {
  return !request_ && std::ranges::all_of(vehicle_.ecus, [&](const EcuConfig& ecu) {
    const auto entry = ecu.id ? heartbeats_.find(*ecu.id) : heartbeats_.end();
    return entry != heartbeats_.end() && entry->second.state == EcuState::operational &&
           now - entry->second.time < vehicle_.timeouts.heartbeat;
  });
}

void VehicleStatus::print(std::ostream& out, TimePoint now) const {
  std::vector<EcuId> ids;
  std::size_t longest_name = 0;
  for (const auto& ecu : vehicle_.ecus) {
    longest_name = std::max(longest_name, ecu.name.size());
    if (ecu.id) {
      ids.push_back(*ecu.id);
    }
  }
  for (const auto& [id, heartbeat] : heartbeats_) {
    if (std::ranges::find(vehicle_.ecus, std::optional{id}, &EcuConfig::id) == vehicle_.ecus.end()) {
      ids.push_back(id);
    }
  }
  for (const auto id : ids) {
    longest_name = std::max(longest_name, name_of(id, vehicle_).size());
  }
  const int name_width = static_cast<int>(longest_name) + 2;
  constexpr int state_width = 13;
  out << std::left << std::setw(name_width) << "ECU" << std::setw(state_width) << "STATE"
      << "LAST HEARTBEAT\n";
  for (const auto id : ids) {
    out << std::setw(name_width) << name_of(id, vehicle_) << std::setw(state_width);
    const auto entry = heartbeats_.find(id);
    if (entry == heartbeats_.end()) {
      out << "unknown" << "none heard\n";
      continue;
    }
    const auto& [state, time] = entry->second;
    out << to_string(state) << std::chrono::duration_cast<std::chrono::milliseconds>(now - time).count()
        << " ms ago\n";
  }
  for (const auto& ecu : vehicle_.ecus) {
    if (!ecu.id) {
      out << std::setw(name_width) << ecu.name << std::setw(state_width) << "unknown" << "has no id\n";
    }
  }
  if (request_) {
    out << "Safe state requested: " << name_of(request_->ecu, vehicle_) << ' ' << to_string(request_->kind)
        << '\n';
  }
}

}  // namespace zerometal::cli
