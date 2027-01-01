#include "event_log.hpp"

#include <algorithm>
#include <system_error>
#include <utility>

namespace zerometal::cli {

EventLog::EventLog(const std::string& interface, std::string path, VehicleConfig vehicle)
    : vehicle_{std::move(vehicle)},
      bus_{std::in_place, interface, SocketCanTransport::Timestamps::on},
      file_{std::move(path)} {}

void EventLog::write(std::vector<Event> events) {
  add_requests(events);
  if (events.empty()) {
    return;
  }
  std::ranges::stable_sort(events, {}, &Event::time);
  for (const auto& event : events) {
    file_.write_line(format_event(event));
  }
  file_.flush();
  written_ += events.size();
}

std::string EventLog::summary() const {
  return "logged " + std::to_string(written_) + " events in " + file_.path();
}

void EventLog::add_requests(std::vector<Event>& events) {
  try {
    while (const auto entry = bus_ ? bus_->receive_with_time() : std::nullopt) {
      // Repeated in every cycle of the safety ECU.
      const auto request = decode_safe_state_request(entry->frame);
      if (request && request != last_request_) {
        last_request_ = request;
        events.push_back({.time = entry->time,
                          .ecu = name_of(request->ecu, vehicle_),
                          .content = SafeStateRequested{request->kind}});
      }
    }
  } catch (const std::system_error&) {
    // The ECUs fail for the same reason, and that they end still belongs in the log.
    bus_.reset();
  }
}

}  // namespace zerometal::cli
