#include <chrono>
#include <ostream>
#include <thread>

#include "cli.hpp"
#include "commands.hpp"
#include "vehicle_status.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal::cli {

int status(const std::string& interface, std::ostream& out) {
  using std::chrono::steady_clock;
  constexpr std::chrono::milliseconds listening_time{200};  // Ten heartbeat periods.
  constexpr std::chrono::milliseconds poll_interval{1};

  SocketCanTransport bus{interface};
  VehicleStatus vehicle;
  const auto deadline = steady_clock::now() + listening_time;
  TimePoint now = steady_clock::now();
  for (; now < deadline; now = steady_clock::now()) {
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
