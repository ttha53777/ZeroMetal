#include "zerometal/ecu_main.hpp"

#include <algorithm>
#include <charconv>
#include <csignal>
#include <exception>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "zerometal/duration.hpp"
#include "zerometal/ecu.hpp"
#include "zerometal/fault.hpp"
#include "zerometal/faulty_transport.hpp"
#include "zerometal/periodic_schedule.hpp"
#include "zerometal/protocol.hpp"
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
  EcuOptions options;
  std::vector<Fault> faults;  ///< In the order in which they are to be injected.
};

/// Parses `1` to `255`.
std::optional<EcuId> parse_id(std::string_view text) {
  std::uint8_t id = 0;
  const auto* const end = text.data() + text.size();
  const auto [parsed_to, error] = std::from_chars(text.data(), end, id);
  if (error != std::errc{} || parsed_to != end || id == 0) {
    return std::nullopt;
  }
  return EcuId{id};
}

/// Stores a parsed value, or returns false if there is none.
template <typename T>
bool assign(T& target, const std::optional<T>& value) {
  if (value) {
    target = *value;
  }
  return value.has_value();
}

/// Applies one option other than `--monitor`. Returns false if it is unknown or its value is invalid.
bool apply(std::string_view option, std::string_view value, Arguments& result) {
  auto& options = result.options;
  if (option == "--id") {
    return assign(options.id, parse_id(value));
  }
  if (option == "--name") {
    options.name = value;
    return !value.empty();
  }
  if (option == "--startup-timeout") {
    return assign(options.startup_timeout, parse_duration(value));
  }
  if (option == "--heartbeat-timeout") {
    return assign(options.heartbeat_timeout, parse_duration(value));
  }
  const auto fault = parse_fault(value);
  if (option != "--fault" || !fault || fault->kind == FaultKind::crash) {
    return false;
  }
  result.faults.push_back(*fault);
  return true;
}

std::optional<Arguments> parse(std::span<char* const> arguments, const EcuOptions& defaults) {
  if (arguments.size() < 2 || arguments.size() % 2 != 0) {
    return std::nullopt;
  }
  Arguments result{.interface = arguments[1], .options = defaults, .faults = {}};
  std::vector<EcuId> monitored;
  for (auto rest = arguments.subspan(2); !rest.empty(); rest = rest.subspan(2)) {
    const std::string_view option{rest[0]};
    if (option != "--monitor") {
      if (!apply(option, rest[1], result)) {
        return std::nullopt;
      }
    } else if (!assign(monitored.emplace_back(), parse_id(rest[1]))) {
      return std::nullopt;
    }
  }
  if (!monitored.empty()) {
    result.options.monitored = std::move(monitored);
  }
  std::ranges::stable_sort(result.faults, {}, &Fault::time);
  return result;
}

/// Spends `duration` as if the controller were still working, but without using the processor, so that
/// only this ECU is slow. In steps, so that a request to stop takes effect.
void overrun(Duration duration) {
  constexpr Duration step = std::chrono::milliseconds{10};
  const auto end = monotonic_now() + duration;
  while (stop_requested == 0 && monotonic_now() < end) {
    std::this_thread::sleep_until(std::min(end, monotonic_now() + step));
  }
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

void run(const Arguments& arguments, const ControllerFactory& make_controller) {
  const auto& options = arguments.options;
  SocketCanTransport bus{arguments.interface};
  // Seeded by ECU, so that a fault given to several ECUs does not hit the same frames of each.
  // A freeze spares heartbeats: it models an ECU that is alive but has old data.
  const auto heartbeat = encode(Heartbeat{.sender = options.id, .state = EcuState::starting, .sequence = 0});
  FaultyTransport transport{bus, static_cast<std::uint32_t>(options.id), heartbeat.id()};
  const auto start = monotonic_now();
  const auto controller = make_controller(options, start);
  Ecu ecu{options.id, *controller, transport, options.cycles_per_heartbeat};
  PeriodicSchedule schedule{start, options.control_period};

  Duration overrun_per_cycle{};
  auto next_fault = arguments.faults.begin();
  auto reported_state = ecu.state();
  while (stop_requested == 0) {
    const auto now = monotonic_now();
    for (; next_fault != arguments.faults.end() && now - start >= next_fault->time; ++next_fault) {
      if (next_fault->kind == FaultKind::overrun) {
        overrun_per_cycle = next_fault->delay;
      } else {
        transport.inject(*next_fault);
      }
      log(options.name, "injected fault " + format_fault(*next_fault));
    }
    // If the network is congested, the next cycle tries again.
    static_cast<void>(transport.advance(now));
    ecu.run_cycle(now);
    if (ecu.state() != reported_state) {
      reported_state = ecu.state();
      log(options.name, to_string(reported_state));
    }
    overrun(overrun_per_cycle);
    sleep_until(schedule.next(monotonic_now()), transport);
  }
  log(options.name, "stopped, " + std::to_string(schedule.missed_deadlines()) + " missed deadlines, " +
                        std::to_string(transport.dropped_count()) + " dropped frames");
}

}  // namespace

int ecu_main(int argc, char** argv, const EcuOptions& defaults, const ControllerFactory& make_controller) {
  const auto arguments = parse(std::span{argv, static_cast<std::size_t>(argc)}, defaults);
  if (!arguments) {
    std::cerr << "Usage: zerometal-" << defaults.name
              << " <can-interface> [--id <1-255>] [--name <name>] [--monitor <1-255>]...\n"
                 "       [--startup-timeout <time>] [--heartbeat-timeout <time>] [--fault <fault>]...\n";
    return 2;
  }
  const auto& name = arguments->options.name;
  if (std::signal(SIGTERM, request_stop) == SIG_ERR || std::signal(SIGINT, request_stop) == SIG_ERR) {
    log(name, "cannot install signal handlers");
    return 1;
  }
  try {
    run(*arguments, make_controller);
    return 0;
  } catch (const std::exception& error) {
    log(name, error.what());
    return 1;
  }
}

}  // namespace zerometal
