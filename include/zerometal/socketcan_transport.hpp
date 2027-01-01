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
/// Extended, remote, error and CAN FD frames on the bus are ignored. All of these but error frames can be
/// counted. The receive queue is the kernel's socket buffer, bounded by the system default
/// (`net.core.rmem_default`).
class SocketCanTransport final : public Transport {
 public:
  /// Whether the kernel records when it receives each frame.
  enum class Timestamps : std::uint8_t { off, on };
  /// What to do with frames that CanFrame cannot represent.
  enum class UnsupportedFrames : std::uint8_t { ignore, count };

  /// Throws std::system_error if the interface does not exist, is not a CAN interface or is down.
  explicit SocketCanTransport(const std::string& interface, Timestamps timestamps = Timestamps::off,
                              UnsupportedFrames unsupported = UnsupportedFrames::ignore);

  [[nodiscard]] bool send(const CanFrame& frame) override;
  [[nodiscard]] std::optional<CanFrame> receive() override;
  /// Like receive(), with the time at which the kernel received the frame, however long it was queued. Throws
  /// std::system_error if timestamps are off.
  [[nodiscard]] std::optional<TimedFrame> receive_with_time();
  /// The kernel counts in 32 bits, so the value wraps after 2^32 - 1 dropped frames.
  [[nodiscard]] std::uint64_t dropped_count() const noexcept override;
  /// The unsupported frames that receive() has passed over, or 0 if they are ignored.
  [[nodiscard]] std::uint64_t unsupported_count() const noexcept { return unsupported_count_; }
  /// For poll(): readable when a frame is waiting, which can be an unsupported one.
  [[nodiscard]] int descriptor() const noexcept { return socket_.get(); }

 private:
  FileDescriptor socket_;
  std::uint64_t unsupported_count_ = 0;
};

}  // namespace zerometal
