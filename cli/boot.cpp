#include <net/if.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <iterator>
#include <list>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "bus_watcher.hpp"
#include "checks.hpp"
#include "cli.hpp"
#include "commands.hpp"
#include "control_socket.hpp"
#include "event_log.hpp"
#include "machine_monitor.hpp"
#include "recorder.hpp"
#include "stop_signal.hpp"
#include "supervisor.hpp"
#include "vehicle.hpp"
#include "zerometal/can_frame.hpp"
#include "zerometal/can_log.hpp"
#include "zerometal/duration.hpp"
#include "zerometal/observed_time.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal::cli {
namespace {

using std::chrono::steady_clock;

/// Writes one line in a single call, because the ECUs write to the same terminal.
void log(std::ostream& err, const std::string& message) { err << "zerometal: " + message + "\n"; }

/// Explains which interface of an ECU is missing.
void require_interfaces(const VehicleConfig& vehicle) {
  for (const auto& ecu : vehicle.ecus) {
    if (!ecu.interface.empty() && ::if_nametoindex(ecu.interface.c_str()) == 0) {
      throw std::runtime_error{"the interface " + ecu.interface + " of " + ecu.name +
                               " does not exist; if it is to be a virtual one, create it with: sudo "
                               "scripts/setup-vcan.sh " +
                               ecu.interface};
    }
  }
}

/// Listens for a few heartbeat periods for ECUs that `boot` has not started. Returns an interface that has
/// some. External ones may run already. Throws std::system_error if an interface is unusable.
std::optional<std::string> find_running_ecus(const std::string& interface, const VehicleConfig& vehicle) {
  constexpr std::chrono::milliseconds listening_time{100};
  constexpr std::chrono::milliseconds poll_interval{1};

  SocketCanTransport bus{interface};
  // Nobody else is to use the interfaces of programs that do not know ZeroMetal, or the bus if it only has
  // them.
  std::list<std::pair<std::string, SocketCanTransport>> silent;
  const bool has_ids =
      std::ranges::any_of(vehicle.ecus, [](const EcuConfig& ecu) { return ecu.id.has_value(); });
  for (const auto& ecu : vehicle.ecus) {
    if (!ecu.command.empty()) {
      silent.emplace_back(std::piecewise_construct, std::forward_as_tuple(ecu.interface),
                          std::forward_as_tuple(ecu.interface, SocketCanTransport::Timestamps::off,
                                                SocketCanTransport::UnsupportedFrames::count));
    }
  }
  const TimePoint start = steady_clock::now();
  ObservedTime time{start, ecus::safety_timeouts.max_step};
  while (time.advance(steady_clock::now()) < start + listening_time) {
    for (auto& [name, connection] : silent) {
      if (connection.receive() || connection.unsupported_count() > 0) {
        return name;
      }
    }
    const auto frame = bus.receive();
    if (!frame) {
      std::this_thread::sleep_for(poll_interval);
    } else if (!has_ids) {
      return interface;
    } else if (const auto heartbeat = decode_heartbeat(*frame)) {
      const auto ecu = std::ranges::find(vehicle.ecus, std::optional{heartbeat->sender}, &EcuConfig::id);
      if (ecu == vehicle.ecus.end() || !ecu->external) {
        return interface;
      }
    }
  }
  return std::nullopt;
}

/// Tells the user what `boot` expects of the ECUs that it does not start.
void announce_external_ecus(const VehicleConfig& vehicle, std::ostream& err) {
  for (const auto& ecu : vehicle.ecus) {
    if (ecu.external && ecu.id) {
      const auto heartbeat = encode(Heartbeat{.sender = *ecu.id, .state = EcuState::starting, .sequence = 0});
      std::ostringstream text;
      text << ecu.name << " is external: expecting its heartbeats, with CAN identifier 0x" << std::hex
           << std::uppercase << heartbeat.id() << ", within " << format_duration(vehicle.timeouts.startup);
      log(err, text.str());
    }
  }
}

/// The vehicle can run without one, so a problem with it only costs the control commands.
void start_control_server(std::optional<ControlServer>& server, const std::string& interface,
                          std::ostream& err) {
  try {
    server.emplace(interface);
  } catch (const std::exception& error) {
    log(err, std::string{"cannot be controlled by other commands: "} + error.what());
  }
}

/// Handles every request but a shutdown.
void handle(const ControlRequest& request, Supervisor& vehicle, Duration now) {
  const std::string_view text = request.text();
  const auto command_end = text.find(' ');
  const auto command = text.substr(0, command_end);
  const auto rest = command_end == std::string_view::npos ? std::string_view{} : text.substr(command_end + 1);
  if (command == "inspect") {
    const auto description = vehicle.describe(rest, now);
    description ? request.succeed(*description) : request.fail("no ECU is called " + std::string{rest});
    return;
  }
  const auto ecu_end = rest.rfind(' ');
  const auto fault =
      ecu_end == std::string_view::npos ? std::nullopt : parse_fault_without_time(rest.substr(ecu_end + 1));
  if (command != "fault" || !fault) {
    request.fail("boot does not understand the request");
    return;
  }
  const auto problem = vehicle.inject(rest.substr(0, ecu_end), *fault, now);
  problem ? request.fail(*problem) : request.succeed("");
}

std::string format_metres(std::uint32_t millimetres) {
  constexpr double millimetres_per_metre = 1000;
  std::ostringstream text;
  text << std::fixed << std::setprecision(1) << millimetres / millimetres_per_metre << " m";
  return text.str();
}

/// What has happened since the last call. Also tells the user when the vehicle stops.
std::vector<Event> collect_events(Supervisor& vehicle, BusWatcher& bus, std::ostream& err) {
  auto events = vehicle.take_events();
  for (auto& event : bus.poll()) {
    if (const auto* const stop = std::get_if<VehicleStopped>(&event.content)) {
      log(err, "the vehicle stopped after " + format_metres(stop->distance) +
                   (stop->braking_distance
                        ? ", " + format_metres(*stop->braking_distance) + " after the driver braked"
                        : ", before the driver braked"));
    }
    events.push_back(std::move(event));
  }
  return events;
}

/// The files that a run writes if they were requested. A problem with one ends that file but not the run.
class RunFiles {
 public:
  /// Throws if a requested file cannot be started.
  RunFiles(const BootOptions& options, std::ostream& err) : err_{&err} {
    if (!options.recording.empty()) {
      recorder_.emplace(options.interface, options.recording);
    }
    if (!options.events.empty()) {
      event_log_.emplace(options.events);
    }
  }

  void update(std::vector<Event> events) {
    attempt(recorder_, "recording", [](Recorder& recorder) { recorder.update(); });
    attempt(event_log_, "event log", [&](EventLog& log) { log.write(std::move(events)); });
  }

  /// Writes what is left. Returns false if a file ended early.
  bool finish(std::vector<Event> events) {
    update(std::move(events));
    if (recorder_) {
      log(*err_, recorder_->summary());
    }
    if (event_log_) {
      log(*err_, event_log_->summary());
    }
    return !failed_;
  }

 private:
  template <typename Writer, typename Action>
  void attempt(std::optional<Writer>& writer, const std::string& name, Action action) {
    if (!writer) {
      return;
    }
    try {
      action(*writer);
    } catch (const std::runtime_error& error) {
      log(*err_, "the " + name + " has ended early: " + error.what());
      writer.reset();
      failed_ = true;
    }
  }

  std::ostream* err_;
  std::optional<Recorder> recorder_;
  std::optional<EventLog> event_log_;
  bool failed_ = false;
};

/// Puts the frames on the bus that the user wants there.
class FrameSender {
 public:
  /// Throws std::system_error if the interface is unusable.
  explicit FrameSender(const BootOptions& options) : frames_{options.frames} {
    std::ranges::stable_sort(frames_, {}, &ScheduledFrame::time);
    if (!frames_.empty()) {
      bus_.emplace(options.interface);
    }
  }

  /// Sends what is due, in order. What the interface refuses is sent in a later call.
  std::vector<Event> update(Duration now) {
    std::vector<Event> events;
    while (bus_ && next_ < frames_.size() && frames_[next_].time <= now) {
      refused_ = !bus_->send(frames_[next_].frame);
      if (refused_) {
        break;
      }
      events.push_back({.time = log_time_now(), .ecu = {}, .content = FrameSent{frames_[next_].frame}});
      ++next_;
    }
    return events;
  }

  /// Returns false, and tells the user, if a frame that was due could not be sent.
  [[nodiscard]] bool finish(std::ostream& err) const {
    if (refused_) {
      log(err, "the bus did not accept " + format_frame(frames_[next_].frame));
    }
    return !refused_;
  }

 private:
  std::vector<ScheduledFrame> frames_;
  std::size_t next_ = 0;
  bool refused_ = false;  ///< The interface did not take the next one.
  std::optional<SocketCanTransport> bus_;
};

/// The patterns that the bus is to be watched for, each once.
std::vector<CanFrame> patterns_of(const std::vector<Check>& checks) {
  std::vector<CanFrame> patterns;
  for (const auto& check : checks) {
    if (is_about_frames(check.kind) && std::ranges::find(patterns, check.pattern) == patterns.end()) {
      patterns.push_back(check.pattern);
    }
  }
  return patterns;
}

/// Tells the user the result of a check.
Event announce(const Check& check, const CheckResult& result, std::ostream& err) {
  const std::string failure = result.inconclusive ? " is INCONCLUSIVE: " : " FAILED: ";
  log(err, "check " + check.text + (result.passed ? " passed: " : failure) + result.detail);
  return {.time = log_time_now(),
          .ecu = {},
          .content = CheckEvaluated{.check = check.text,
                                    .passed = result.passed,
                                    .inconclusive = result.inconclusive,
                                    .detail = result.detail}};
}

/// Tells the user what makes the times of this run unreliable.
void warn(const Event& event, std::ostream& err) {
  const auto milliseconds = [](Duration duration) {
    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(duration).count()) + " ms";
  };
  if (const auto* const stall = std::get_if<MachineStalled>(&event.content)) {
    log(err, "this machine stalled for " + milliseconds(stall->duration) + ", which can affect the result");
  } else if (const auto* const clock = std::get_if<ClockChanged>(&event.content)) {
    log(err, "the clock of this machine was changed by " + milliseconds(clock->change) +
                 ", which can affect the result");
  }
}

/// A check that failed for certain counts more than one that is inconclusive.
int exit_status(bool trustworthy, const std::vector<CheckResult>& results) {
  const bool failed = std::ranges::any_of(
      results, [](const CheckResult& result) { return !result.passed && !result.inconclusive; });
  if (!trustworthy || failed) {
    return exit_failure;
  }
  return std::ranges::all_of(results, &CheckResult::passed) ? exit_success : exit_inconclusive;
}

/// Answers all requests but those to shut down, which are added to `shutdown_requests`.
void handle_requests(std::optional<ControlServer>& server, Supervisor& vehicle, Duration now,
                     std::vector<ControlRequest>& shutdown_requests) {
  if (!server) {
    return;
  }
  for (auto& request : server->poll()) {
    if (request.text() == "shutdown") {
      shutdown_requests.push_back(std::move(request));
    } else {
      handle(request, vehicle, now);
    }
  }
}

}  // namespace

int boot(const BootOptions& options, std::ostream& err) {
  constexpr std::chrono::milliseconds poll_interval{10};

  // The heartbeats of a second vehicle would hide the loss of an ECU.
  require_interfaces(options.vehicle);
  if (const auto interface = find_running_ecus(options.interface, options.vehicle)) {
    log(err, "ECUs are already running on " + *interface);
    return exit_failure;
  }

  handle_stop_signals();
  RunFiles files{options, err};
  if (!options.captures.empty() && !std::filesystem::create_directory(options.captures)) {
    throw std::runtime_error{options.captures + " already exists"};
  }
  std::optional<ControlServer> server;
  start_control_server(server, options.interface, err);
  BusWatcher bus{options.interface, options.vehicle, patterns_of(options.checks)};
  FrameSender sender{options};
  Supervisor vehicle{options, err};
  CheckMonitor monitor{options.vehicle};
  const auto start = steady_clock::now();
  log(err, "running on " + options.interface + (options.duration ? "" : ", press Ctrl-C to stop"));
  announce_external_ecus(options.vehicle, err);

  MachineMonitor machine{read_clocks()};
  std::vector<ControlRequest> shutdown_requests;
  while (!stop_requested() && shutdown_requests.empty() && vehicle.any_running()) {
    const Duration now = steady_clock::now() - start;
    vehicle.update(now);
    auto events = collect_events(vehicle, bus, err);
    std::ranges::move(sender.update(now), std::back_inserter(events));
    for (const auto& event : machine.step(read_clocks(), poll_interval)) {
      warn(event, err);
      events.push_back(event);
    }
    std::ranges::for_each(events, [&](const Event& event) { monitor.observe(event); });
    files.update(std::move(events));
    handle_requests(server, vehicle, now, shutdown_requests);
    if (options.duration && now >= *options.duration) {
      break;
    }
    std::this_thread::sleep_for(poll_interval);
  }

  // Before the ECUs are stopped, as what they do then is not part of the scenario.
  const bool sent = sender.finish(err);
  std::vector<CheckResult> results;
  std::vector<Event> announcements;
  for (const auto& check : options.checks) {
    results.push_back(monitor.evaluate(check));
    announcements.push_back(announce(check, results.back(), err));
  }
  files.update(std::move(announcements));

  const bool clean = vehicle.shutdown();
  const bool written = files.finish(collect_events(vehicle, bus, err));
  // Gone before the reply, so that whoever asked can start another vehicle at once.
  server.reset();
  for (const auto& request : shutdown_requests) {
    request.succeed("");
  }
  return exit_status(clean && sent && written, results);
}

}  // namespace zerometal::cli
