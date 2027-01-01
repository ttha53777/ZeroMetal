#pragma once

#include <cstdint>
#include <optional>

#include "zerometal/can_frame.hpp"
#include "zerometal/transport.hpp"

namespace zerometal {

/// Passes frames through to another transport until a communication fault is injected. The controller
/// using it cannot tell. Holds a reference: the other transport must outlive it.
class FaultyTransport final : public Transport {
 public:
  explicit FaultyTransport(Transport& transport) noexcept : transport_{&transport} {}

  /// From now on, accepts and discards every outgoing frame. Receiving still works.
  void mute() noexcept { muted_ = true; }
  [[nodiscard]] bool muted() const noexcept { return muted_; }

  [[nodiscard]] bool send(const CanFrame& frame) override;
  [[nodiscard]] std::optional<CanFrame> receive() override;
  [[nodiscard]] std::uint64_t dropped_count() const noexcept override;

 private:
  Transport* transport_;
  bool muted_ = false;
};

}  // namespace zerometal
