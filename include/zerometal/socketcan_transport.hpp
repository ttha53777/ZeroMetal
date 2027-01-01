#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "zerometal/can_frame.hpp"
#include "zerometal/can_log.hpp"
#include "zerometal/file_descriptor.hpp"
#include "zerometal/transport.hpp"

namespace zerometal {

/// Transport over a Linux CAN interface, such as `vcan0`. Available on Linux only.
///
/// Extended, remote, error and CAN FD frames on the bus are ignored. The receive queue is the
/// kernel's socket buffer, bounded by the system default (`net.core.rmem_default`).
class SocketCanTransport final : public Transport {
 public:
  /// Whether the kernel records when it receives each frame.
  enum class Timestamps : std::uint8_t { off, on };

  /// Throws std::system_error if the interface does not exist, is not a CAN interface or is down.
  explicit SocketCanTransport(const std::string& interface, Timestamps timestamps = Timestamps::off);

  [[nodiscard]] bool send(const CanFrame& frame) override;
  [[nodiscard]] std::optional<CanFrame> receive() override;
  /// Like receive(), with the time at which the kernel received the frame, however long it was queued. Throws
  /// std::system_error if timestamps are off.
  [[nodiscard]] std::optional<TimedFrame> receive_with_time();
  /// The kernel counts in 32 bits, so the value wraps after 2^32 - 1 dropped frames.
  [[nodiscard]] std::uint64_t dropped_count() const noexcept override;

 private:
  FileDescriptor socket_;
};

}  // namespace zerometal
