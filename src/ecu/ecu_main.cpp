#include "zerometal/ecu_main.hpp"

#include <csignal>
#include <exception>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <thread>

#include "zerometal/ecu.hpp"
#include "zerometal/periodic_schedule.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal {
namespace {

// A signal handler can only communicate through a global of this type.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
volatile std::sig_atomic_t stop_requested = 0;

extern "C" void request_stop(int /*signal*/) { stop_requested = 1; }

TimePoint monotonic_now() { return std::chrono::steady_clock::now(); }

std::string_view to_string(EcuState state) {
  switch (state) {
    case EcuState::starting:
      return "starting";
    case EcuState::operational:
      return "operational";
    case EcuState::safe_state:
      return "safe state";
  }
  return "unknown";
}

/// Writes one line in a single call, so that lines from ECUs sharing a terminal do not interleave.
void log(const std::string& name, std::string_view message) {
  std::string line = name;
  line.append(": ").append(message).append("\n");
  std::cerr << line;
}

void run(const std::string& interface, const EcuOptions& options, const ControllerFactory& make_controller) {
  SocketCanTransport transport{interface};
  const auto start = monotonic_now();
  const auto controller = make_controller(start);
  Ecu ecu{options.id, *controller, transport, options.cycles_per_heartbeat};
  PeriodicSchedule schedule{start, options.control_period};

  auto reported_state = ecu.state();
  while (stop_requested == 0) {
    ecu.run_cycle(monotonic_now());
    if (ecu.state() != reported_state) {
      reported_state = ecu.state();
      log(options.name, to_string(reported_state));
    }
    std::this_thread::sleep_until(schedule.next(monotonic_now()));
  }
  log(options.name, "stopped, " + std::to_string(schedule.missed_deadlines()) + " missed deadlines, " +
                        std::to_string(transport.dropped_count()) + " dropped frames");
}

}  // namespace

int ecu_main(int argc, char** argv, const EcuOptions& options, const ControllerFactory& make_controller) {
  const std::span arguments{argv, static_cast<std::size_t>(argc)};
  if (arguments.size() != 2) {
    std::cerr << "Usage: zerometal-" << options.name << " <can-interface>\n";
    return 2;
  }
  if (std::signal(SIGTERM, request_stop) == SIG_ERR || std::signal(SIGINT, request_stop) == SIG_ERR) {
    log(options.name, "cannot install signal handlers");
    return 1;
  }
  try {
    run(arguments.back(), options, make_controller);
    return 0;
  } catch (const std::exception& error) {
    log(options.name, error.what());
    return 1;
  }
}

}  // namespace zerometal
