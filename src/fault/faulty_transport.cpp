#include "zerometal/faulty_transport.hpp"

namespace zerometal {

bool FaultyTransport::send(const CanFrame& frame) { return muted_ || transport_->send(frame); }

std::optional<CanFrame> FaultyTransport::receive() { return transport_->receive(); }

std::uint64_t FaultyTransport::dropped_count() const noexcept { return transport_->dropped_count(); }

}  // namespace zerometal
