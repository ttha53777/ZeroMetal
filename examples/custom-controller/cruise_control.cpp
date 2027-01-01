// A custom ECU that depends on a value from another one: a cruise control that disengages when the vehicle
// speed is stale. It only decides whether it may be active; it does not control anything.

#include <chrono>
#include <memory>
#include <span>

#include "speed.hpp"
#include "zerometal/can_frame.hpp"
#include "zerometal/controller.hpp"
#include "zerometal/ecu_main.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/safety_state_machine.hpp"
#include "zerometal/value_monitor.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

/// Five values in a row may be missing or repeated.
constexpr Duration speed_timeout = 50ms;

class CruiseControl final : public Controller {
 public:
  CruiseControl(std::span<const EcuId> monitored, SafetyTimeouts timeouts, TimePoint start)
      : peers_{monitored, timeouts, start}, speed_{speed_timeout, timeouts.max_step, start} {}

  void on_frame(const CanFrame& frame, TimePoint now) override {
    if (const auto heartbeat = decode_heartbeat(frame)) {
      peers_.on_heartbeat(heartbeat->sender, now);
    } else if (decode_safe_state_request(frame)) {
      disengaged_ = true;
    } else if (const auto value = decode_sensor_value(frame); value && value->sensor == speed_sensor_number) {
      speed_.on_value(value->counter, now);
    }
  }

  EcuState on_cycle(TimePoint now, Transport& /*transport*/) override {
    const auto peers = peers_.update(now);
    const bool speed_is_fresh = speed_.is_fresh(now);
    speed_was_fresh_ = speed_was_fresh_ || speed_is_fresh;
    // Stays disengaged even if the speed recovers, as a driver would have to engage it again.
    disengaged_ =
        disengaged_ || peers == SafetyState::safe_state_requested || (speed_was_fresh_ && !speed_is_fresh);
    if (disengaged_) {
      return EcuState::safe_state;
    }
    return peers == SafetyState::nominal && speed_is_fresh ? EcuState::operational : EcuState::starting;
  }

 private:
  SafetyStateMachine peers_;
  ValueMonitor speed_;
  bool speed_was_fresh_ = false;
  bool disengaged_ = false;
};

}  // namespace

int main(int argc, char** argv) {
  const EcuOptions defaults{.id = EcuId{5},
                            .name = "cruise-control",
                            .monitored = {EcuId::safety},
                            .startup_timeout = 500ms,
                            .heartbeat_timeout = 60ms};
  return ecu_main(argc, argv, defaults, [](const EcuOptions& options, TimePoint start) {
    const SafetyTimeouts timeouts{.startup = options.startup_timeout,
                                  .heartbeat = options.heartbeat_timeout,
                                  .max_step = options.control_period * 3 / 2};
    return std::make_unique<CruiseControl>(options.monitored, timeouts, start);
  });
}
