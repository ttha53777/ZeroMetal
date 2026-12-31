#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "zerometal/can_frame.hpp"
#include "zerometal/transport.hpp"

namespace zerometal {

class InMemoryTransport;

/// Connects InMemoryTransport instances within one process.
///
/// Frames are delivered synchronously, in the order they are sent; identifier-based arbitration is
/// not modelled. The bus and its transports must be used from a single thread, and the bus must
/// outlive every transport connected to it.
class InMemoryBus {
 public:
  InMemoryBus() = default;
  InMemoryBus(const InMemoryBus&) = delete;
  InMemoryBus& operator=(const InMemoryBus&) = delete;
  InMemoryBus(InMemoryBus&&) = delete;
  InMemoryBus& operator=(InMemoryBus&&) = delete;
  ~InMemoryBus() = default;

 private:
  friend class InMemoryTransport;

  std::vector<InMemoryTransport*> transports_;
};

/// Transport over an InMemoryBus, connected from construction to destruction.
class InMemoryTransport final : public Transport {
 public:
  /// Allocates a receive queue of `queue_capacity` frames; no later operation allocates.
  /// Throws std::invalid_argument if the capacity is zero.
  InMemoryTransport(InMemoryBus& bus, std::size_t queue_capacity);
  InMemoryTransport(const InMemoryTransport&) = delete;
  InMemoryTransport& operator=(const InMemoryTransport&) = delete;
  InMemoryTransport(InMemoryTransport&&) = delete;
  InMemoryTransport& operator=(InMemoryTransport&&) = delete;
  ~InMemoryTransport() override;

  /// Always accepts the frame. A peer whose queue is full discards it and keeps its older frames.
  [[nodiscard]] bool send(const CanFrame& frame) override;
  [[nodiscard]] std::optional<CanFrame> receive() override;
  [[nodiscard]] std::uint64_t dropped_count() const noexcept override { return dropped_count_; }

 private:
  void enqueue(const CanFrame& frame) noexcept;

  InMemoryBus* bus_;
  std::vector<CanFrame> queue_;  // Ring buffer; its size is the capacity.
  std::size_t head_ = 0;
  std::size_t pending_ = 0;
  std::uint64_t dropped_count_ = 0;
};

}  // namespace zerometal
