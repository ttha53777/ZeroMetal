#include "recorder.hpp"

#include <utility>

#include "zerometal/can_log.hpp"

namespace zerometal::cli {

Recorder::Recorder(const std::string& interface, std::string path)
    : interface_{interface}, bus_{interface, SocketCanTransport::Timestamps::on}, file_{std::move(path)} {}

void Recorder::update() {
  const auto frames_before = frames_;
  while (const auto entry = bus_.receive_with_time()) {
    file_.write_line(format_log_line(*entry, interface_));
    ++frames_;
  }
  if (frames_ != frames_before) {
    file_.flush();
  }
}

std::string Recorder::summary() const {
  const auto lost = bus_.dropped_count();
  return "recorded " + std::to_string(frames_) + " frames in " + file_.path() +
         (lost > 0 ? ", lost " + std::to_string(lost) : "");
}

}  // namespace zerometal::cli
