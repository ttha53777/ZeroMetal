#include "zerometal/ecu_main.hpp"

#include <algorithm>
#include <csignal>
#include <exception>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "zerometal/ecu.hpp"
#include "zerometal/fault.hpp"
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
  std::vector<Fault> faults;  ///< In the order in which they are to be injected.
};

std::optional<Arguments> parse(std::span<char* const> arguments) {
  if (arguments.size() < 2 || arguments.size() % 2 != 0) {
    return std::nullopt;
  }
  Arguments result{.interface = arguments[1], .faults = {}};
  for (auto rest = arguments.subspan(2); !rest.empty(); rest = rest.subspan(2)) {
    const auto fault = parse_fault(rest[1]);
    if (std::string_view{rest[0]} != "--fault" || !fault || fault->kind == FaultKind::crash) {
      return std::nullopt;
    }
    result.faults.push_back(*fault);
  }
  std::ranges::stable_sort(result.faults, {}, &Fault::time);
  return result;
}

/// Sleeps until `time`, sending delayed frames when they are due.
void sleep_until(TimePoint time, FaultyTransport& transport) {
  for (auto release = transport.next_release(); release && *release < time;
       release = transport.next_release()) {
    std::this_thread::sleep_until(*release);
    if (!transport.advance(monotonic_now())) {
      break;  // Congested: the next cycle tries again.
    }
  }
  std::this_thread::sleep_until(time);
}

void run(const Arguments& arguments, const EcuOptions& options, const ControllerFactory& make_controller) {
  SocketCanTransport bus{arguments.interface};
  // Seeded by ECU, so that a fault given to several ECUs does not hit the same frames of each.
  FaultyTransport transport{bus, static_cast<std::uint32_t>(options.id)};
  const auto start = monotonic_now();
  const auto controller = make_controller(start);
  Ecu ecu{options.id, *controller, transport, options.cycles_per_heartbeat};
  PeriodicSchedule schedule{start, options.control_period};

  auto next_fault = arguments.faults.begin();
  auto reported_state = ecu.state();
  while (stop_requested == 0) {
    const auto now = monotonic_now();
    for (; next_fault != arguments.faults.end() && now - start >= next_fault->time; ++next_fault) {
      transport.inject(*next_fault);
      log(options.name, "injected fault " + format_fault(*next_fault));
    }
    // If the network is congested, the next cycle tries again.
    static_cast<void>(transport.advance(now));
    ecu.run_cycle(now);
    if (ecu.state() != reported_state) {
      reported_state = ecu.state();
      log(options.name, to_string(reported_state));
    }
    sleep_until(schedule.next(monotonic_now()), transport);
  }
  log(options.name, "stopped, " + std::to_string(schedule.missed_deadlines()) + " missed deadlines, " +
                        std::to_string(transport.dropped_count()) + " dropped frames");
}

}  // namespace

int ecu_main(int argc, char** argv, const EcuOptions& options, const ControllerFactory& make_controller) {
  const auto arguments = parse(std::span{argv, static_cast<std::size_t>(argc)});
  if (!arguments) {
    std::cerr << "Usage: zerometal-" << options.name << " <can-interface> [--fault <fault>]...\n";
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
