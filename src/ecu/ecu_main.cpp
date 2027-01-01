#include "zerometal/ecu_main.hpp"

#include <algorithm>
#include <charconv>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "zerometal/can_log.hpp"
#include "zerometal/capture.hpp"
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
#include "zerometal/replay.hpp"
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
  std::string capture;        ///< The file to write, or empty.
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
  if (option == "--capture") {
    result.capture = value;
    return !value.empty();
  }
  const auto fault = parse_fault(value);
  if (option != "--fault" || !fault || fault->kind == FaultKind::crash) {
    return false;
  }
  result.faults.push_back(*fault);
  return true;
}

/// Parses the interface and the options that follow it.
std::optional<Arguments> parse(std::span<const std::string> arguments, const EcuOptions& defaults) {
  if (arguments.size() % 2 == 0) {
    return std::nullopt;
  }
  Arguments result{
      .interface = arguments[0], .options = defaults, .control_fd = {}, .capture = {}, .faults = {}};
  std::vector<EcuId> monitored;
  for (auto rest = arguments.subspan(1); !rest.empty(); rest = rest.subspan(2)) {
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

/// The program and those of its arguments that matter for a replay. Faults act between the controller and the
/// network, so their effect on the controller is part of what is captured.
CaptureHeader describe_run(const std::string& program, std::span<const std::string> arguments,
                           TimePoint start) {
  CaptureHeader header{
      .program = std::filesystem::absolute(program).string(), .arguments = {arguments[0]}, .start = start};
  for (auto rest = arguments.subspan(1); !rest.empty(); rest = rest.subspan(2)) {
    if (rest[0] != "--control-fd" && rest[0] != "--capture" && rest[0] != "--fault") {
      header.arguments.insert(header.arguments.end(), {rest[0], rest[1]});
    }
  }
  return header;
}

/// The file with the capture of a run, if one was requested. A problem with it ends the capture but not the
/// run.
class Capture {
 public:
  /// Throws if a requested capture cannot be started.
  Capture(const Arguments& arguments, Transport& transport)
      : name_{arguments.options.name}, path_{arguments.capture}, transport_{&transport} {
    if (path_.empty()) {
      return;
    }
    if (std::filesystem::exists(path_)) {
      throw std::runtime_error{path_ + " already exists"};
    }
    file_.open(path_);
    if (!file_) {
      throw std::runtime_error{"cannot create " + path_};
    }
  }

  void start(const CaptureHeader& header) {
    if (!path_.empty()) {
      capturing_.emplace(*transport_, file_, header);
    }
  }

  /// What the controller is to use.
  [[nodiscard]] Transport& transport() { return capturing_ ? *capturing_ : *transport_; }

  void begin_cycle(TimePoint now) {
    if (capturing_) {
      capturing_->begin_cycle(now);
    }
  }

  void end_cycle() {
    if (!capturing_) {
      return;
    }
    capturing_->end_cycle();
    if (!file_ && !failed_) {
      failed_ = true;
      log(name_, "the capture has ended early: cannot write to " + path_);
    }
  }

  [[nodiscard]] bool failed() const noexcept { return failed_; }

 private:
  std::string name_;
  std::string path_;
  Transport* transport_;
  std::ofstream file_;
  std::optional<CapturingTransport> capturing_;
  bool failed_ = false;
};

std::string format_seconds(Duration time) {
  constexpr int decimals = 6;
  std::ostringstream text;
  text << std::fixed << std::setprecision(decimals) << std::chrono::duration<double>{time}.count();
  return text.str();
}

/// Implements `--replay`. Returns the exit status.
int replay_capture(const std::string& path, const EcuOptions& defaults,
                   const ControllerFactory& make_controller) {
  std::ifstream file{path};
  CaptureReader capture{file};
  const auto arguments = parse(capture.header().arguments, defaults);
  if (!arguments) {
    throw CaptureError{"the capture has arguments that this program does not accept"};
  }
  const auto& name = arguments->options.name;
  const auto result =
      replay(capture, arguments->options, make_controller, [&](Duration time, EcuState state) {
        std::cout << std::setw(12) << format_seconds(time) << "  " << name << ' ' << to_string(state) << '\n';
      });
  if (const auto& difference = result.difference) {
    const auto& captured = difference->captured;
    std::cout << name << ": differs from the capture in cycle " << difference->cycle << ", "
              << format_seconds(difference->time) << " s after the start\n  captured: "
              << (captured ? std::string{to_string(captured->use)} + ' ' + format_frame(captured->frame)
                           : "end of the cycle")
              << "\n  replayed: "
              << (difference->sent ? "sent " + format_frame(*difference->sent) : "end of the cycle") << '\n';
    return 1;
  }
  std::cout << name << ": same as the capture in all " << result.cycles << " cycles, with " << result.received
            << " frames received and " << result.sent << " sent\n";
  return 0;
}

/// Returns false if a requested capture is not complete.
bool run(const std::string& program, std::span<const std::string> command_line, const Arguments& arguments,
         const ControllerFactory& make_controller) {
  const auto& options = arguments.options;
  SocketCanTransport bus{arguments.interface};
  // Seeded by ECU, so that a fault given to several ECUs does not hit the same frames of each.
  // A freeze spares heartbeats: it models an ECU that is alive but has old data.
  const auto heartbeat = encode(Heartbeat{.sender = options.id, .state = EcuState::starting, .sequence = 0});
  FaultyTransport transport{bus, static_cast<std::uint32_t>(options.id), heartbeat.id()};
  Capture capture{arguments, transport};
  const auto start = monotonic_now();
  capture.start(describe_run(program, command_line, start));
  const auto controller = make_controller(options, start);
  Ecu ecu{options.id, *controller, capture.transport(), options.cycles_per_heartbeat};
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
    capture.begin_cycle(now);
    ecu.run_cycle(now);
    capture.end_cycle();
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
  return !capture.failed();
}

}  // namespace

int ecu_main(int argc, char** argv, const EcuOptions& defaults, const ControllerFactory& make_controller) {
  const std::span given{argv, static_cast<std::size_t>(argc)};
  const std::vector<std::string> command_line(given.begin() + (given.empty() ? 0 : 1), given.end());
  if (command_line.size() == 2 && command_line[0] == "--replay") {
    try {
      return replay_capture(command_line[1], defaults, make_controller);
    } catch (const std::exception& error) {
      log(defaults.name, error.what());
      return 1;
    }
  }
  const auto arguments = parse(command_line, defaults);
  if (!arguments) {
    std::cerr << "Usage: zerometal-" << defaults.name
              << " <can-interface> [--id <1-255>] [--name <name>] [--monitor <1-255>]...\n"
                 "       [--startup-timeout <time>] [--heartbeat-timeout <time>] [--fault <fault>]...\n"
                 "       [--control-fd <fd>] [--capture <file>]\n"
                 "       zerometal-"
              << defaults.name << " --replay <file>\n";
    return 2;
  }
  const auto& name = arguments->options.name;
  if (std::signal(SIGTERM, request_stop) == SIG_ERR || std::signal(SIGINT, request_stop) == SIG_ERR) {
    log(name, "cannot install signal handlers");
    return 1;
  }
  try {
    return run(given[0], command_line, *arguments, make_controller) ? 0 : 1;
  } catch (const std::exception& error) {
    log(name, error.what());
    return 1;
  }
}

}  // namespace zerometal
