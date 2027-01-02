#include "bus_watcher.hpp"

#include <algorithm>
#include <string_view>
#include <system_error>
#include <utility>

#include "checks.hpp"
#include "vehicle.hpp"
#include "zerometal/log_time.hpp"

namespace zerometal::cli {
namespace {

bool has_controller(const VehicleConfig& vehicle, std::string_view controller) {
  return std::ranges::find(vehicle.ecus, controller, &EcuConfig::controller) != vehicle.ecus.end();
}

}  // namespace

BusWatcher::BusWatcher(const std::string& interface, VehicleConfig vehicle, std::vector<CanFrame> patterns)
    : vehicle_{std::move(vehicle)},
      patterns_{std::move(patterns)},
      has_safety_{has_controller(vehicle_, ecus::safety_controller)},
      has_plant_{has_controller(vehicle_, ecus::plant_controller)},
      bus_{std::in_place, interface, SocketCanTransport::Timestamps::on} {}

std::vector<Event> BusWatcher::poll() {
  std::vector<Event> events;
  try {
    while (const auto entry = bus_ ? bus_->receive_with_time() : std::nullopt) {
      match(*entry, events);
      handle(*entry, events);
    }
    if (bus_ && bus_->dropped_count() != dropped_) {
      const auto missed = bus_->dropped_count() - std::exchange(dropped_, bus_->dropped_count());
      events.push_back({.time = log_time_now(), .ecu = {}, .content = FramesMissed{missed}});
    }
  } catch (const std::system_error&) {
    // The ECUs fail for the same reason, which their exits show.
    bus_.reset();
  }
  return events;
}

void BusWatcher::match(const TimedFrame& entry, std::vector<Event>& events) {
  std::erase_if(patterns_, [&](const CanFrame& pattern) {
    if (!matches(entry.frame, pattern)) {
      return false;
    }
    events.push_back(
        {.time = entry.time, .ecu = {}, .content = FrameMatched{.pattern = pattern, .frame = entry.frame}});
    return true;
  });
}

void BusWatcher::handle(const TimedFrame& entry, std::vector<Event>& events) {
  if (const auto request = decode_safe_state_request(entry.frame); request && has_safety_) {
    // Repeated in every cycle of the safety ECU.
    if (request != last_request_) {
      last_request_ = request;
      events.push_back({.time = entry.time,
                        .ecu = name_of(request->ecu, vehicle_),
                        .content = SafeStateRequested{request->kind}});
    }
  } else if (const auto heartbeat = decode_heartbeat(entry.frame)) {
    // The others report their state to `boot`, with the exact time.
    const auto ecu = std::ranges::find(vehicle_.ecus, std::optional{heartbeat->sender}, &EcuConfig::id);
    if (ecu == vehicle_.ecus.end() || ecu->has_messages()) {
      return;
    }
    const auto [last, is_first] = states_.try_emplace(heartbeat->sender, heartbeat->state);
    if (is_first || last->second != heartbeat->state) {
      last->second = heartbeat->state;
      events.push_back({.time = entry.time, .ecu = ecu->name, .content = heartbeat->state});
    }
  } else if (const auto motion = decode_vehicle_motion(entry.frame); motion && has_plant_) {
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
