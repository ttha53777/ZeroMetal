#pragma once

#include <cstdint>
#include <optional>

#include "zerometal/can_frame.hpp"

namespace zerometal {

/// One controller's connection to a broadcast CAN network.
///
/// Neither operation blocks. Both throw std::system_error if the connection is no longer usable.
class Transport {
 public:
  Transport(const Transport&) = delete;
  Transport& operator=(const Transport&) = delete;
  Transport(Transport&&) = delete;
  Transport& operator=(Transport&&) = delete;
  virtual ~Transport() = default;

  /// Offers a frame to every other connection on the network; the sender does not receive it.
  /// Returns false if the frame was not accepted because the network is congested; the caller may
  /// retry. Returning true does not mean that any peer received the frame.
  [[nodiscard]] virtual bool send(const CanFrame& frame) = 0;

  /// Removes and returns the oldest pending frame, or nullopt if there is none.
  [[nodiscard]] virtual std::optional<CanFrame> receive() = 0;

  /// Number of incoming frames discarded so far because the receive queue was full.
  [[nodiscard]] virtual std::uint64_t dropped_count() const noexcept = 0;

 protected:
  Transport() = default;
};

}  // namespace zerometal
