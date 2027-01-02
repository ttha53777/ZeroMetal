#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "zerometal/child_process.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/file_descriptor.hpp"

namespace zerometal {

struct EcuProcessSpec {
  std::string name;
  std::string executable;  ///< Path to the file; PATH is not searched.
  std::vector<std::string> arguments;
  /// Whether its standard input is a socket for messages, see Runtime::ecu_message_fd. Otherwise it is empty.
  bool has_messages = true;
};

struct EcuExit {
  std::string name;
  ExitStatus status;

  friend bool operator==(const EcuExit&, const EcuExit&) = default;
};

/// Runs a set of ECU processes. Available on Linux only.
///
/// Observes exits but does not restart ECUs or tell other ECUs: they must notice through the network.
/// Destruction kills every ECU still running. See ChildProcess for the constraint on threads.
class Runtime {
 public:
  /// The file descriptor on which an ECU exchanges messages with the runtime: its standard input, which is a
  /// socket for send_message() and receive_message(). An ECU may ignore it.
  static constexpr int ecu_message_fd = 0;

  /// Starts every ECU in order. If one cannot be started, kills the others and throws
  /// std::system_error. Throws std::invalid_argument if two have the same name.
  explicit Runtime(const std::vector<EcuProcessSpec>& ecus);

  /// Returns the ECUs that have ended since the last call, without blocking.
  std::vector<EcuExit> poll();

  /// Sends a signal to an ECU, or does nothing if it has ended. Throws std::invalid_argument if there
  /// is no ECU with that name.
  void signal(std::string_view name, int number);

  /// Sends a message to an ECU without blocking. Returns false if it has ended or does not keep up. Throws
  /// std::invalid_argument if there is no ECU with that name.
  [[nodiscard]] bool send(std::string_view name, std::string_view message);

  /// Returns the next message from an ECU, or nullopt if none is waiting. Throws like send().
  [[nodiscard]] std::optional<std::string> receive(std::string_view name);

  /// Returns the process identifier of an ECU, which may have ended. Throws like send().
  [[nodiscard]] pid_t process_id(std::string_view name) const;

  /// Asks every ECU to stop with SIGTERM and blocks until all have ended, sending SIGKILL to any that
  /// remain after `grace_period`. Returns the ECUs that ended since the last call to poll().
  std::vector<EcuExit> shutdown(Duration grace_period);

 private:
  struct Ecu {
    std::string name;
    FileDescriptor socket;
    ChildProcess process;
    bool exit_reported = false;
  };

  /// Throws std::invalid_argument if there is no ECU with that name.
  [[nodiscard]] std::size_t index_of(std::string_view name) const;

  /// Adds newly ended ECUs to `exits` and returns whether any are still running.
  bool collect(std::vector<EcuExit>& exits);
  void signal_all(int number);

  std::vector<Ecu> ecus_;
};

}  // namespace zerometal
