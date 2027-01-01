#include <chrono>
#include <ostream>
#include <thread>

#include "cli.hpp"
#include "commands.hpp"
#include "vehicle_status.hpp"
#include "zerometal/observed_time.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal::cli {

int status(const BootOptions& options, std::ostream& out) {
  using std::chrono::steady_clock;
  constexpr std::chrono::milliseconds listening_time{200};  // Ten heartbeat periods.
  constexpr std::chrono::milliseconds poll_interval{1};

  SocketCanTransport bus{options.interface};
  VehicleStatus vehicle{options.vehicle};
  const TimePoint start = steady_clock::now();
  // Like the ECUs, does not mistake a pause of this process for their silence.
  ObservedTime time{start, options.vehicle.timeouts.max_step};
  TimePoint now = start;
  for (; now < start + listening_time; now = time.advance(steady_clock::now())) {
    if (const auto frame = bus.receive()) {
      vehicle.on_frame(*frame, now);
    } else {
      std::this_thread::sleep_for(poll_interval);
    }
  }
  vehicle.print(out, now);
  return vehicle.operational(now) ? exit_success : exit_failure;
}

}  // namespace zerometal::cli
