#pragma once

#include "zerometal/can_frame.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/transport.hpp"

namespace zerometal {

/// Application logic of one ECU, called by Ecu once per control cycle.
///
/// Implementations must not block, sleep or read a clock: `now` is the only source of time, which
/// lets the same logic run live and in simulation.
class Controller {
 public:
  Controller(const Controller&) = delete;
  Controller& operator=(const Controller&) = delete;
  Controller(Controller&&) = delete;
  Controller& operator=(Controller&&) = delete;
  virtual ~Controller() = default;

  /// Handles one received frame. Called before on_cycle(), in order of arrival.
  virtual void on_frame(const CanFrame& frame, TimePoint now) = 0;

  /// Runs one control cycle and returns the state to publish in heartbeats.
  virtual EcuState on_cycle(TimePoint now, Transport& transport) = 0;

 protected:
  Controller() = default;
};

}  // namespace zerometal
