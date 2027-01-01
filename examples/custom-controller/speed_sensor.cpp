// A custom ECU: publishes a simulated vehicle speed in every control cycle until the vehicle enters its
// safe state.

#include <chrono>
#include <cstdint>
#include <memory>
#include <span>

#include "speed.hpp"
#include "zerometal/can_frame.hpp"
#include "zerometal/controller.hpp"
#include "zerometal/ecu_main.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

class SpeedSensor final : public Controller {
 public:
  SpeedSensor(std::span<const EcuId> monitored, SafetyTimeouts timeouts, TimePoint start)
      : monitor_{monitored, timeouts, start}, start_{start} {}

  void on_frame(const CanFrame& frame, TimePoint now) override {
    if (const auto heartbeat = decode_heartbeat(frame)) {
      monitor_.on_heartbeat(heartbeat->sender, now);
    } else if (decode_safe_state_request(frame)) {
      safe_state_requested_ = true;
    }
  }

  EcuState on_cycle(TimePoint now, Transport& transport) override {
    const auto state = monitor_.update(now);
    if (safe_state_requested_ || state == SafetyState::safe_state_requested) {
      return EcuState::safe_state;
    }
    publish_speed(now, transport);
    return state == SafetyState::nominal ? EcuState::operational : EcuState::starting;
  }

 private:
  /// Accelerates from 0 to 100 km/h in ten seconds, over and over.
  void publish_speed(TimePoint now, Transport& transport) {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>((now - start_) % 10s);
    const SensorValue speed{.sensor = speed_sensor_number,
                            .value = static_cast<std::int32_t>(elapsed.count()),
                            .counter = counter_++};
    // If the network is congested this value is lost; the next cycle sends a newer one.
    static_cast<void>(transport.send(encode(speed)));
  }

  SafetyStateMachine monitor_;
  TimePoint start_;
  std::uint8_t counter_ = 0;
  bool safe_state_requested_ = false;
};

}  // namespace

int main(int argc, char** argv) {
  // `zerometal boot` replaces these values with those in the vehicle's configuration file.
  const EcuOptions defaults{.id = EcuId{4},
                            .name = "speed-sensor",
                            .monitored = {EcuId::safety},
                            .startup_timeout = 500ms,
                            .heartbeat_timeout = 60ms};
  return ecu_main(argc, argv, defaults, [](const EcuOptions& options, TimePoint start) {
    // A pause of this process counts for at most one and a half cycles towards the timeouts.
    const SafetyTimeouts timeouts{.startup = options.startup_timeout,
                                  .heartbeat = options.heartbeat_timeout,
                                  .max_step = options.control_period * 3 / 2};
    return std::make_unique<SpeedSensor>(options.monitored, timeouts, start);
  });
}
