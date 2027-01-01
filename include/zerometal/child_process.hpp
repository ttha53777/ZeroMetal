#pragma once

#include <sys/types.h>

#include <optional>
#include <string>
#include <vector>

namespace zerometal {

/// How a process ended: by exiting with a code, or killed by a signal.
struct ExitStatus {
  bool signaled;
  int value;  ///< Signal number if `signaled`, otherwise the exit code.

  friend bool operator==(const ExitStatus&, const ExitStatus&) = default;
};

/// Owns a child process, which is killed and reaped on destruction. Available on Linux only.
///
/// The kernel also kills the child if the thread that created it ends, including when this process
/// is killed, so create it from a thread that lives as long as the child should. The child runs in
/// its own process group: Ctrl-C in a terminal reaches only the parent, which decides what to do.
class ChildProcess {
 public:
  /// Runs the file at `path`; PATH is not searched. The child's standard input is a duplicate of
  /// `standard_input`, or that of this process if negative. Throws std::system_error if it cannot be
  /// executed.
  ChildProcess(const std::string& path, const std::vector<std::string>& arguments, int standard_input = -1);
  ChildProcess(const ChildProcess&) = delete;
  ChildProcess& operator=(const ChildProcess&) = delete;
  ChildProcess(ChildProcess&& other) noexcept;
  ChildProcess& operator=(ChildProcess&&) = delete;
  ~ChildProcess();

  /// Returns the exit status once the child has ended, without blocking.
  std::optional<ExitStatus> poll();

  [[nodiscard]] pid_t id() const noexcept { return pid_; }

  /// Sends a signal. Does nothing if poll() has already reported the exit.
  void signal(int number);

 private:
  pid_t pid_ = -1;  // Negative if moved from.
  std::optional<ExitStatus> status_;
};

}  // namespace zerometal
