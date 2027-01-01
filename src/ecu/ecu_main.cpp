#include "zerometal/ecu_main.hpp"

#include <algorithm>
#include <charconv>
#include <csignal>
#include <cstddef>
#include <cstdint>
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
#include "zerometal/duration_histogram.hpp"
#include "zerometal/ecu.hpp"
#include "zerometal/ecu_report.hpp"
#include "zerometal/fault.hpp"
#include "zerometal/faulty_transport.hpp"
#include "zerometal/log_time.hpp"
#include "zerometal/message_socket.hpp"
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
  std::optional<int> control_fd;
  std::vector<Fault> faults;  ///< In the order in which they are to be injected.
};

/// Parses a whole number that is not negative.
template <typename Number>
std::optional<Number> parse_number(std::string_view text) {
  Number number{};
  const auto* const end = text.data() + text.size();
  const auto [parsed_to, error] = std::from_chars(text.data(), end, number);
  return error == std::errc{} && parsed_to == end && !text.starts_with('-') ? std::optional{number}
                                                                            : std::nullopt;
}

/// Parses `1` to `255`.
std::optional<EcuId> parse_id(std::string_view text) {
  const auto id = parse_number<std::uint8_t>(text);
  return id && *id != 0 ? std::optional{EcuId{*id}} : std::nullopt;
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
  if (option == "--control-fd") {
    result.control_fd = parse_number<int>(value);
    return result.control_fd.has_value();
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
  Arguments result{.interface = arguments[1], .options = defaults, .control_fd = {}, .faults = {}};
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

/// Tells the runtime what happens in this ECU, if there is one to tell.
class Reporter {
 public:
  explicit Reporter(std::optional<int> control_fd) : control_fd_{control_fd} {}

  void state(EcuState state) { static_cast<void>(send(state)); }
  void fault(const Fault& fault) { static_cast<void>(send(fault)); }

  /// Called in every cycle. Sends the number at regular intervals, and earlier after a change.
  void missed_deadlines(std::uint64_t total, TimePoint now) {
    constexpr std::chrono::milliseconds interval{500};
    constexpr std::chrono::milliseconds interval_after_change{100};
    if (!sent_ || now - *sent_ >= (total == reported_ ? interval : interval_after_change)) {
      sent_ = now;
      last_missed_deadlines(total);
    }
  }

  /// Sends the number at once.
  void last_missed_deadlines(std::uint64_t total) {
    // If it cannot be sent, the next one makes up for it.
    if (send(MissedDeadlines{total})) {
      reported_ = total;
    }
  }

  /// Called in every cycle. Sends the timing at regular intervals.
  void timing(const DurationHistogram& start_delay, const DurationHistogram& duration, TimePoint now) {
    constexpr std::chrono::milliseconds interval{500};
    if (!timing_sent_ || now - *timing_sent_ >= interval) {
      timing_sent_ = now;
      last_timing(start_delay, duration);
    }
  }

  /// Sends the timing at once.
  void last_timing(const DurationHistogram& start_delay, const DurationHistogram& duration) {
    static_cast<void>(send(CycleTiming{
        .cycles = duration.count(), .start_delay = start_delay.summary(), .duration = duration.summary()}));
  }

 private:
  bool send(const decltype(EcuReport::content)& content) {
    return control_fd_ &&
           send_message(*control_fd_, format_report({.time = log_time_now(), .content = content}));
  }

  std::optional<int> control_fd_;
  std::optional<TimePoint> sent_;  ///< When missed deadlines were last reported.
  std::uint64_t reported_ = 0;
  std::optional<TimePoint> timing_sent_;
};

/// Applies faults to an ECU: those given at the start when they are due, and those received as messages.
class FaultInjector {
 public:
  FaultInjector(const Arguments& arguments, FaultyTransport& transport, Reporter& reporter)
      : name_{arguments.options.name},
        control_fd_{arguments.control_fd},
        planned_{arguments.faults},
        transport_{&transport},
        reporter_{&reporter} {}

  void update(Duration now) {
    while (next_ < planned_.size() && planned_[next_].time <= now) {
      inject(planned_[next_++]);
    }
    // Limits the work of one cycle; messages beyond it wait for the next.
    constexpr int max_messages = 8;
    for (int i = 0; control_fd_ && i < max_messages; ++i) {
      const auto message = receive_message(*control_fd_);
      if (!message) {
        break;
      }
      if (message->empty()) {
        control_fd_.reset();  // Closed by the other side.
      } else {
        handle(*message);
      }
    }
  }

  /// The time that every cycle takes longer.
  [[nodiscard]] Duration overrun_per_cycle() const noexcept { return overrun_per_cycle_; }

 private:
  void handle(std::string_view message) {
    constexpr std::string_view command = "fault ";
    const auto fault =
        message.starts_with(command) ? parse_fault(message.substr(command.size())) : std::nullopt;
    if (fault && fault->kind != FaultKind::crash) {
      inject(*fault);
    } else {
      log(name_, "ignored an invalid message");
    }
  }

  void inject(const Fault& fault) {
    if (fault.kind == FaultKind::overrun) {
      overrun_per_cycle_ = fault.delay;
    } else {
      transport_->inject(fault);
    }
    reporter_->fault(fault);
    log(name_, "injected fault " + format_fault(fault));
  }

  std::string name_;
  std::optional<int> control_fd_;
  std::vector<Fault> planned_;
  std::size_t next_ = 0;
  FaultyTransport* transport_;
  Reporter* reporter_;
  Duration overrun_per_cycle_{};
};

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

  Reporter reporter{arguments.control_fd};
  FaultInjector faults{arguments, transport, reporter};
  auto reported_state = ecu.state();
  reporter.state(reported_state);
  DurationHistogram start_delay;
  DurationHistogram duration;
  auto scheduled = start;
  while (stop_requested == 0) {
    const auto now = monotonic_now();
    start_delay.add(now - scheduled);
    faults.update(now - start);
    reporter.missed_deadlines(schedule.missed_deadlines(), now);
    // If the network is congested, the next cycle tries again.
    static_cast<void>(transport.advance(now));
    ecu.run_cycle(now);
    if (ecu.state() != reported_state) {
      reported_state = ecu.state();
      reporter.state(reported_state);
      log(options.name, to_string(reported_state));
    }
    overrun(faults.overrun_per_cycle());
    const auto end = monotonic_now();
    duration.add(end - now);
    reporter.timing(start_delay, duration, end);
    scheduled = schedule.next(monotonic_now());
    sleep_until(scheduled, transport);
  }
  reporter.last_missed_deadlines(schedule.missed_deadlines());
  reporter.last_timing(start_delay, duration);
  log(options.name, "stopped, " + std::to_string(schedule.missed_deadlines()) + " missed deadlines, " +
                        std::to_string(transport.dropped_count()) + " dropped frames");
}

}  // namespace

int ecu_main(int argc, char** argv, const EcuOptions& defaults, const ControllerFactory& make_controller) {
  const auto arguments = parse(std::span{argv, static_cast<std::size_t>(argc)}, defaults);
  if (!arguments) {
    std::cerr << "Usage: zerometal-" << defaults.name
              << " <can-interface> [--id <1-255>] [--name <name>] [--monitor <1-255>]...\n"
                 "       [--startup-timeout <time>] [--heartbeat-timeout <time>] [--fault <fault>]...\n"
                 "       [--control-fd <fd>]\n";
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
