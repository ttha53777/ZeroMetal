#pragma once

#include <chrono>
#include <string>
#include <string_view>
#include <vector>

#include "zerometal/file_descriptor.hpp"

namespace zerometal::cli {

/// Connects commands to the `boot` that runs on an interface, through a Unix socket in a directory that only
/// the same user can access. Available on Linux only.

/// A command that waits for its reply. Closing it without one tells the sender that `boot` has ended.
class ControlRequest {
 public:
  ControlRequest(std::string text, FileDescriptor connection);

  [[nodiscard]] const std::string& text() const noexcept { return text_; }

  /// Replies with a result or the description of an error. Does nothing if the sender no longer waits.
  void succeed(std::string_view result) const noexcept;
  void fail(std::string_view error) const noexcept;

 private:
  std::string text_;
  FileDescriptor connection_;
};

class ControlServer {
 public:
  /// Connections served at once. Others wait.
  static constexpr std::size_t max_connections = 8;

  /// Replaces a socket left behind by a `boot` that was killed. Throws std::runtime_error if another one is
  /// listening for the interface or if the directory is not private, and std::system_error if the socket
  /// cannot be created.
  explicit ControlServer(const std::string& interface);
  ControlServer(const ControlServer&) = delete;
  ControlServer& operator=(const ControlServer&) = delete;
  ControlServer(ControlServer&&) = delete;
  ControlServer& operator=(ControlServer&&) = delete;
  /// Removes the socket.
  ~ControlServer();

  /// Returns the requests that have arrived, without blocking.
  std::vector<ControlRequest> poll();

 private:
  struct Connection {
    FileDescriptor socket;
    std::chrono::steady_clock::time_point accepted_at;
  };

  std::string path_;
  FileDescriptor socket_;
  std::vector<Connection> connections_;  // Those whose request has not arrived.
};

/// Sends a request to the `boot` on the interface and returns the result. Throws std::runtime_error with a
/// message for the user if there is none, it replies with an error or it does not reply within ten seconds.
[[nodiscard]] std::string send_control_request(const std::string& interface, std::string_view request);

}  // namespace zerometal::cli
