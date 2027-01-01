#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "zerometal/child_process.hpp"
#include "zerometal/clock.hpp"

namespace zerometal {

struct EcuProcessSpec {
  std::string name;
  std::string executable;  ///< Path to the file; PATH is not searched.
  std::vector<std::string> arguments;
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
  /// Starts every ECU in order. If one cannot be started, kills the others and throws
  /// std::system_error. Throws std::invalid_argument if two have the same name.
  explicit Runtime(const std::vector<EcuProcessSpec>& ecus);

  /// Returns the ECUs that have ended since the last call, without blocking.
  std::vector<EcuExit> poll();

  /// Sends a signal to an ECU, or does nothing if it has ended. Throws std::invalid_argument if there
  /// is no ECU with that name.
  void signal(std::string_view name, int number);

  /// Asks every ECU to stop with SIGTERM and blocks until all have ended, sending SIGKILL to any that
  /// remain after `grace_period`. Returns the ECUs that ended since the last call to poll().
  std::vector<EcuExit> shutdown(Duration grace_period);

 private:
  struct Ecu {
    std::string name;
    ChildProcess process;
    bool exit_reported = false;
  };

  /// Adds newly ended ECUs to `exits` and returns whether any are still running.
  bool collect(std::vector<EcuExit>& exits);
  void signal_all(int number);

  std::vector<Ecu> ecus_;
};

}  // namespace zerometal
