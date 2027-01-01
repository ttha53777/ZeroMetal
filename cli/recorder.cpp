#include "recorder.hpp"

#include <filesystem>
#include <stdexcept>
#include <utility>

#include "zerometal/can_log.hpp"

namespace zerometal::cli {

Recorder::Recorder(const std::string& interface, std::string path)
    : interface_{interface}, path_{std::move(path)}, bus_{interface, SocketCanTransport::Timestamps::on} {
  if (std::filesystem::exists(path_)) {
    throw std::runtime_error{path_ + " already exists"};
  }
  file_.open(path_);
  if (!file_) {
    throw std::runtime_error{"cannot create " + path_};
  }
}

void Recorder::update() {
  const auto frames_before = frames_;
  while (const auto entry = bus_.receive_with_time()) {
    file_ << format_log_line(*entry, interface_) << '\n';
    ++frames_;
  }
  // Leaves complete lines behind if this process is killed.
  if (frames_ != frames_before && !file_.flush()) {
    throw std::runtime_error{"cannot write to " + path_};
  }
}

std::string Recorder::summary() const {
  const auto lost = bus_.dropped_count();
  return "recorded " + std::to_string(frames_) + " frames in " + path_ +
         (lost > 0 ? ", lost " + std::to_string(lost) : "");
}

}  // namespace zerometal::cli
