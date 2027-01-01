#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "event.hpp"
#include "output_file.hpp"

namespace zerometal::cli {

/// Writes the events of a run to a file, one JSON object per line.
class EventLog {
 public:
  /// Throws std::runtime_error if the file exists or cannot be created.
  explicit EventLog(std::string path) : file_{std::move(path)} {}

  /// Writes events in the order of their times. Throws std::runtime_error if the file cannot be written.
  void write(std::vector<Event> events);

  /// Describes what was written, for the user.
  [[nodiscard]] std::string summary() const;

 private:
  OutputFile file_;
  std::uint64_t written_ = 0;
};

}  // namespace zerometal::cli
