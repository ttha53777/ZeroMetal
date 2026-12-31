#include "zerometal/ecu.hpp"

#include <stdexcept>

namespace zerometal {

Ecu::Ecu(EcuId id, Controller& controller, Transport& transport, std::uint32_t cycles_per_heartbeat)
    : id_{id}, controller_{&controller}, transport_{&transport}, cycles_per_heartbeat_{cycles_per_heartbeat} {
  if (id == EcuId{0} || cycles_per_heartbeat == 0) {
    throw std::invalid_argument{"Ecu: identifier and heartbeat interval must not be zero"};
  }
}

void Ecu::run_cycle(TimePoint now) {
  for (std::size_t count = 0; count < max_frames_per_cycle; ++count) {
    const auto frame = transport_->receive();
    if (!frame) {
      break;
    }
    controller_->on_frame(*frame, now);
  }

  state_ = controller_->on_cycle(now, *transport_);

  if (cycles_until_heartbeat_ == 0 &&
      transport_->send(encode(Heartbeat{.sender = id_, .state = state_, .sequence = sequence_}))) {
    ++sequence_;
    cycles_until_heartbeat_ = cycles_per_heartbeat_;
  }
  if (cycles_until_heartbeat_ > 0) {
    --cycles_until_heartbeat_;
  }
}

}  // namespace zerometal
