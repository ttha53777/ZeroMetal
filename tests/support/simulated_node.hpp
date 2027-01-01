#pragma once

#include <memory>
#include <utility>

#include "zerometal/controller.hpp"
#include "zerometal/ecu.hpp"
#include "zerometal/fault.hpp"
#include "zerometal/faulty_transport.hpp"
#include "zerometal/in_memory_transport.hpp"

namespace zerometal::testing {

/// An ECU on a simulated bus, without a process.
class Node {
 public:
  Node(InMemoryBus& bus, EcuId id, std::unique_ptr<Controller> controller)
      : bus_transport_{bus, 64}, controller_{std::move(controller)}, ecu_{id, *controller_, transport_, 2} {}

  void run_cycle(TimePoint now) {
    if (running_ && now >= busy_until_) {
      busy_until_ = now + cycle_time_;
      static_cast<void>(transport_.advance(now));  // The simulated bus is never congested.
      ecu_.run_cycle(now);
    }
  }
  /// Makes every cycle from now on take this long, instead of finishing before the next is due.
  void slow_down(Duration cycle_time) { cycle_time_ = cycle_time; }
  void stop() { running_ = false; }
  void inject(const Fault& fault) { transport_.inject(fault); }
  [[nodiscard]] EcuState state() const { return ecu_.state(); }

 private:
  InMemoryTransport bus_transport_;
  FaultyTransport transport_{bus_transport_, 1};
  std::unique_ptr<Controller> controller_;
  Ecu ecu_;
  bool running_ = true;
  Duration cycle_time_{};
  TimePoint busy_until_;
};

}  // namespace zerometal::testing
