#include "event_log.hpp"

#include <algorithm>

namespace zerometal::cli {

void EventLog::write(std::vector<Event> events) {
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

}  // namespace zerometal::cli
