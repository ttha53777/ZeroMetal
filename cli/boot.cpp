#include <chrono>
#include <exception>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "cli.hpp"
#include "commands.hpp"
#include "control_socket.hpp"
#include "recorder.hpp"
#include "stop_signal.hpp"
#include "supervisor.hpp"
#include "vehicle.hpp"
#include "zerometal/observed_time.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal::cli {
namespace {

using std::chrono::steady_clock;

/// Writes one line in a single call, because the ECUs write to the same terminal.
void log(std::ostream& err, const std::string& message) { err << "zerometal: " + message + "\n"; }

/// Listens for a few heartbeat periods. Throws std::system_error if the interface is unusable.
bool has_ecus(const std::string& interface) {
  constexpr std::chrono::milliseconds listening_time{100};
  constexpr std::chrono::milliseconds poll_interval{1};

  SocketCanTransport bus{interface};
  const TimePoint start = steady_clock::now();
  ObservedTime time{start, ecus::safety_timeouts.max_step};
  while (time.advance(steady_clock::now()) < start + listening_time) {
    const auto frame = bus.receive();
    if (!frame) {
      std::this_thread::sleep_for(poll_interval);
    } else if (decode_heartbeat(*frame)) {
      return true;
    }
  }
  return false;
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

/// The recording of a run, if one was requested. A problem with it ends the recording but not the run.
class Recording {
 public:
  /// Throws if a requested recording cannot be started.
  Recording(const BootOptions& options, std::ostream& err) : err_{&err} {
    if (!options.recording.empty()) {
      recorder_.emplace(options.interface, options.recording);
    }
  }

  void update() {
    if (!recorder_) {
      return;
    }
    try {
      recorder_->update();
    } catch (const std::runtime_error& error) {
      log(*err_, std::string{"the recording has ended early: "} + error.what());
      recorder_.reset();
      failed_ = true;
    }
  }

  /// Writes what is left. Returns false if the recording ended early.
  bool finish() {
    update();
    if (recorder_) {
      log(*err_, recorder_->summary());
    }
    return !failed_;
  }

 private:
  std::ostream* err_;
  std::optional<Recorder> recorder_;
  bool failed_ = false;
};

}  // namespace

int boot(const BootOptions& options, std::ostream& err) {
  constexpr std::chrono::milliseconds poll_interval{10};

  // The heartbeats of a second vehicle would hide the loss of an ECU.
  if (has_ecus(options.interface)) {
    log(err, "ECUs are already running on " + options.interface);
    return exit_failure;
  }

  handle_stop_signals();
  Recording recording{options, err};
  std::optional<ControlServer> server;
  start_control_server(server, options.interface, err);
  Supervisor vehicle{options, err};
  const auto start = steady_clock::now();
  log(err, "running on " + options.interface + (options.duration ? "" : ", press Ctrl-C to stop"));

  std::vector<ControlRequest> shutdown_requests;
  while (!stop_requested() && shutdown_requests.empty() && vehicle.any_running()) {
    const Duration now = steady_clock::now() - start;
    vehicle.update(now);
    recording.update();
    if (server) {
      for (auto& request : server->poll()) {
        if (request.text() == "shutdown") {
          shutdown_requests.push_back(std::move(request));
        } else {
          handle(request, vehicle, now);
        }
      }
    }
    if (options.duration && now >= *options.duration) {
      break;
    }
    std::this_thread::sleep_for(poll_interval);
  }

  const bool clean = vehicle.shutdown();
  const bool recorded = recording.finish();
  // Gone before the reply, so that whoever asked can start another vehicle at once.
  server.reset();
  for (const auto& request : shutdown_requests) {
    request.succeed("");
  }
  return clean && recorded ? exit_success : exit_failure;
}

}  // namespace zerometal::cli
