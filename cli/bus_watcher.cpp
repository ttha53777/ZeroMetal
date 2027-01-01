#include "bus_watcher.hpp"

#include <algorithm>
#include <system_error>
#include <utility>

namespace zerometal::cli {

BusWatcher::BusWatcher(const std::string& interface, VehicleConfig vehicle)
    : vehicle_{std::move(vehicle)}, bus_{std::in_place, interface, SocketCanTransport::Timestamps::on} {}

std::vector<Event> BusWatcher::poll() {
  std::vector<Event> events;
  try {
    while (const auto entry = bus_ ? bus_->receive_with_time() : std::nullopt) {
      handle(*entry, events);
    }
  } catch (const std::system_error&) {
    // The ECUs fail for the same reason, which their exits show.
    bus_.reset();
  }
  return events;
}

void BusWatcher::handle(const TimedFrame& entry, std::vector<Event>& events) {
  if (const auto request = decode_safe_state_request(entry.frame)) {
    // Repeated in every cycle of the safety ECU.
    if (request != last_request_) {
      last_request_ = request;
      events.push_back({.time = entry.time,
                        .ecu = name_of(request->ecu, vehicle_),
                        .content = SafeStateRequested{request->kind}});
    }
  } else if (const auto heartbeat = decode_heartbeat(entry.frame)) {
    // The others report their state to `boot`, with the exact time.
    const auto ecu = std::ranges::find(vehicle_.ecus, heartbeat->sender, &EcuConfig::id);
    if (ecu == vehicle_.ecus.end() || !ecu->external) {
      return;
    }
    const auto [last, is_first] = external_states_.try_emplace(ecu->id, heartbeat->state);
    if (is_first || last->second != heartbeat->state) {
      last->second = heartbeat->state;
      events.push_back({.time = entry.time, .ecu = ecu->name, .content = heartbeat->state});
    }
  } else if (const auto motion = decode_vehicle_motion(entry.frame)) {
    if (motion->brake_demand > 0 && !braked_at_) {
      braked_at_ = motion->distance;
      events.push_back({.time = entry.time,
                        .ecu = {},
                        .content = DriverBraked{.speed = motion->speed, .distance = motion->distance}});
    }
    if (motion->speed == 0 && last_motion_.speed > 0) {
      const auto braking = braked_at_ ? std::optional{motion->distance - *braked_at_} : std::nullopt;
      events.push_back(
          {.time = entry.time,
           .ecu = {},
           .content = VehicleStopped{.distance = motion->distance, .braking_distance = braking}});
    }
    last_motion_ = *motion;
  }
}

}  // namespace zerometal::cli
