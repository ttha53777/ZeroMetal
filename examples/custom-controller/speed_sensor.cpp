// A custom ECU: publishes a simulated vehicle speed in every control cycle until the vehicle enters its
// safe state.

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "zerometal/can_frame.hpp"
#include "zerometal/controller.hpp"
#include "zerometal/ecu_main.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/safety_state_machine.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

/// Two data bytes, the high one first: the speed in hundredths of a km/h.
constexpr std::uint32_t speed_frame_id = 0x200;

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
  void publish_speed(TimePoint now, Transport& transport) const {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>((now - start_) % 10s);
    const auto speed = static_cast<std::uint32_t>(elapsed.count());
    const std::array data{static_cast<std::byte>(speed >> 8U), static_cast<std::byte>(speed & 0xFFU)};
    if (const auto frame = CanFrame::create(speed_frame_id, data)) {
      // If the network is congested this value is lost; the next cycle sends a newer one.
      static_cast<void>(transport.send(*frame));
    }
  }

  SafetyStateMachine monitor_;
  TimePoint start_;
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
