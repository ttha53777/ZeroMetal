#pragma once

#include <cstdint>
#include <fstream>
#include <string>

#include "zerometal/socketcan_transport.hpp"

namespace zerometal::cli {

/// Writes every frame on an interface to a file, in the log format of can-utils. Available on Linux only.
class Recorder {
 public:
  /// Starts to listen. Throws std::runtime_error if the file exists or cannot be created, and
  /// std::system_error if the interface is unusable.
  Recorder(const std::string& interface, std::string path);

  /// Writes the frames that have arrived, without waiting for more. Call often enough that the queue of the
  /// socket does not fill up. Throws std::runtime_error if the file cannot be written and std::system_error
  /// if the interface is unusable.
  void update();

  /// Describes what was recorded, for the user.
  [[nodiscard]] std::string summary() const;

 private:
  std::string interface_;
  std::string path_;
  SocketCanTransport bus_;
  std::ofstream file_;
  std::uint64_t frames_ = 0;
};

}  // namespace zerometal::cli
