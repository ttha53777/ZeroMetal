#include "zerometal/in_memory_transport.hpp"

#include <stdexcept>

namespace zerometal {

InMemoryTransport::InMemoryTransport(InMemoryBus& bus, std::size_t queue_capacity)
    : bus_{&bus}, queue_(queue_capacity) {
  if (queue_capacity == 0) {
    throw std::invalid_argument{"InMemoryTransport: queue capacity must be positive"};
  }
  bus_->transports_.push_back(this);
}

InMemoryTransport::~InMemoryTransport() { std::erase(bus_->transports_, this); }

bool InMemoryTransport::send(const CanFrame& frame) {
  for (auto* const transport : bus_->transports_) {
    if (transport != this) {
      transport->enqueue(frame);
    }
  }
  return true;
}

std::optional<CanFrame> InMemoryTransport::receive() {
  if (pending_ == 0) {
    return std::nullopt;
  }
  const CanFrame frame = queue_[head_];
  head_ = (head_ + 1) % queue_.size();
  --pending_;
  return frame;
}

void InMemoryTransport::enqueue(const CanFrame& frame) noexcept {
  if (pending_ == queue_.size()) {
    ++dropped_count_;
    return;
  }
  queue_[(head_ + pending_) % queue_.size()] = frame;
  ++pending_;
}

}  // namespace zerometal
