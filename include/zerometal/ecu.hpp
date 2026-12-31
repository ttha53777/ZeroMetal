#pragma once

#include <cstddef>
#include <cstdint>

#include "zerometal/clock.hpp"
#include "zerometal/controller.hpp"
#include "zerometal/ecu_id.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/transport.hpp"

namespace zerometal {

/// Runs a controller one cycle at a time and publishes its heartbeat.
///
/// Holds references: the controller and transport must outlive it.
class Ecu {
 public:
  /// Limits the work of one cycle; frames beyond it stay queued for the next.
  static constexpr std::size_t max_frames_per_cycle = 256;

  /// Sends a heartbeat in the first cycle and then every `cycles_per_heartbeat` cycles.
  /// Throws std::invalid_argument if `id` or `cycles_per_heartbeat` is zero.
  Ecu(EcuId id, Controller& controller, Transport& transport, std::uint32_t cycles_per_heartbeat);

  /// Runs one cycle: received frames, then control, then the heartbeat if due. A heartbeat the
  /// network does not accept is retried in the next cycle.
  void run_cycle(TimePoint now);

  /// The state reported by the controller in the last cycle.
  [[nodiscard]] EcuState state() const noexcept { return state_; }

 private:
  EcuId id_;
  Controller* controller_;
  Transport* transport_;
  std::uint32_t cycles_per_heartbeat_;
  std::uint32_t cycles_until_heartbeat_ = 0;
  std::uint8_t sequence_ = 0;
  EcuState state_ = EcuState::starting;
};

}  // namespace zerometal
