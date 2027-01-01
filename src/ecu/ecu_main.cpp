#include "zerometal/ecu_main.hpp"

#include <csignal>
#include <exception>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>

#include "zerometal/duration.hpp"
#include "zerometal/ecu.hpp"
#include "zerometal/faulty_transport.hpp"
#include "zerometal/periodic_schedule.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal {
namespace {

// A signal handler can only communicate through a global of this type.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
volatile std::sig_atomic_t stop_requested = 0;

extern "C" void request_stop(int /*signal*/) { stop_requested = 1; }

TimePoint monotonic_now() { return std::chrono::steady_clock::now(); }

/// Writes one line in a single call, so that lines from ECUs sharing a terminal do not interleave.
void log(const std::string& name, std::string_view message) {
  std::string line = name;
  line.append(": ").append(message).append("\n");
  std::cerr << line;
}

struct Arguments {
  std::string interface;
  std::optional<Duration> mute_after;
};

std::optional<Arguments> parse(std::span<char* const> arguments) {
  if (arguments.size() == 2) {
    return Arguments{.interface = arguments.back(), .mute_after = std::nullopt};
  }
  if (arguments.size() == 4 && std::string_view{arguments[2]} == "--mute-after") {
    if (const auto time = parse_duration(arguments.back())) {
      return Arguments{.interface = arguments[1], .mute_after = time};
    }
  }
  return std::nullopt;
}

void run(const Arguments& arguments, const EcuOptions& options, const ControllerFactory& make_controller) {
  SocketCanTransport bus{arguments.interface};
  FaultyTransport transport{bus};
  const auto start = monotonic_now();
  const auto controller = make_controller(start);
  Ecu ecu{options.id, *controller, transport, options.cycles_per_heartbeat};
  PeriodicSchedule schedule{start, options.control_period};

  auto reported_state = ecu.state();
  while (stop_requested == 0) {
    const auto now = monotonic_now();
    if (arguments.mute_after && !transport.muted() && now - start >= *arguments.mute_after) {
      transport.mute();
      log(options.name, "muted by an injected fault");
    }
    ecu.run_cycle(now);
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
  const auto arguments = parse(std::span{argv, static_cast<std::size_t>(argc)});
  if (!arguments) {
    std::cerr << "Usage: zerometal-" << options.name << " <can-interface> [--mute-after <time>]\n";
    return 2;
  }
  if (std::signal(SIGTERM, request_stop) == SIG_ERR || std::signal(SIGINT, request_stop) == SIG_ERR) {
    log(options.name, "cannot install signal handlers");
    return 1;
  }
  try {
    run(*arguments, options, make_controller);
    return 0;
  } catch (const std::exception& error) {
    log(options.name, error.what());
    return 1;
  }
}

}  // namespace zerometal
