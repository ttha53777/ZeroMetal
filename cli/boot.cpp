#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <iterator>
#include <ostream>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "cli.hpp"
#include "commands.hpp"
#include "vehicle.hpp"
#include "zerometal/duration.hpp"
#include "zerometal/fault.hpp"
#include "zerometal/observed_time.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/runtime.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal::cli {
namespace {

// A signal handler can only communicate through a global of this type.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
volatile std::sig_atomic_t stop_requested = 0;

extern "C" void request_stop(int /*signal*/) { stop_requested = 1; }

/// Writes one line in a single call, because the ECUs write to the same terminal.
void log(std::ostream& err, const std::string& message) { err << "zerometal: " + message + "\n"; }

std::string describe(const EcuExit& exit) {
  return exit.name + (exit.status.signaled ? " was ended by signal " : " exited with status ") +
         std::to_string(exit.status.value);
}

/// Listens for a few heartbeat periods. Throws std::system_error if the interface is unusable.
bool has_ecus(const std::string& interface) {
  using std::chrono::steady_clock;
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

std::string to_text(EcuId id) { return std::to_string(static_cast<unsigned int>(id)); }

std::vector<EcuProcessSpec> vehicle_processes(const BootOptions& options) {
  const auto directory = std::filesystem::read_symlink("/proc/self/exe").parent_path();
  std::vector<EcuProcessSpec> processes;
  const auto& [vehicle, timeouts] = options.vehicle;
  for (const auto& [name, id, controller, program] : vehicle) {
    std::vector<std::string> arguments{options.interface,
                                       "--id",
                                       to_text(id),
                                       "--name",
                                       name,
                                       "--startup-timeout",
                                       format_duration(timeouts.startup),
                                       "--heartbeat-timeout",
                                       format_duration(timeouts.heartbeat)};
    // The safety ECU watches every other one, and they watch it. A custom program is never the safety ECU.
    for (const auto& peer : vehicle) {
      if ((controller == ecus::safety_controller) != (peer.controller == ecus::safety_controller)) {
        arguments.insert(arguments.end(), {"--monitor", to_text(peer.id)});
      }
    }
    for (const auto& [target, fault] : options.faults) {
      if (target == name && fault.kind != FaultKind::crash) {
        arguments.insert(arguments.end(), {"--fault", format_fault(fault)});
      }
    }
    processes.push_back(
        {.name = name,
         .executable = program.empty() ? (directory / ("zerometal-" + controller)).string() : program,
         .arguments = std::move(arguments)});
  }
  return processes;
}

/// Kills ECUs at the times given by the crash faults.
class CrashInjector {
 public:
  explicit CrashInjector(const std::vector<EcuFault>& faults) {
    std::ranges::copy_if(faults, std::back_inserter(pending_),
                         [](const EcuFault& entry) { return entry.fault.kind == FaultKind::crash; });
  }

  void inject_due(Duration elapsed, Runtime& runtime, std::ostream& err) {
    const auto [first, last] = std::ranges::stable_partition(
        pending_, [&](const EcuFault& entry) { return entry.fault.time > elapsed; });
    for (auto crash = first; crash != last; ++crash) {
      log(err, "injecting a crash of " + crash->ecu);
      runtime.signal(crash->ecu, SIGKILL);
      injected_.push_back(crash->ecu);
    }
    pending_.erase(first, last);
  }

  [[nodiscard]] bool caused(const EcuExit& exit) const {
    return exit.status == ExitStatus{.signaled = true, .value = SIGKILL} &&
           std::ranges::find(injected_, exit.name) != injected_.end();
  }

 private:
  std::vector<EcuFault> pending_;
  std::vector<std::string> injected_;
};

}  // namespace

int boot(const BootOptions& options, std::ostream& err) {
  using std::chrono::steady_clock;
  constexpr std::chrono::milliseconds poll_interval{10};
  constexpr std::chrono::seconds grace_period{1};

  // The heartbeats of a second vehicle would hide the loss of an ECU.
  if (has_ecus(options.interface)) {
    log(err, "ECUs are already running on " + options.interface);
    return exit_failure;
  }

  if (std::signal(SIGINT, request_stop) == SIG_ERR || std::signal(SIGTERM, request_stop) == SIG_ERR) {
    throw std::system_error{errno, std::system_category(), "cannot install signal handlers"};
  }

  CrashInjector crashes{options.faults};
  Runtime runtime{vehicle_processes(options)};
  const auto start = steady_clock::now();
  log(err, "running on " + options.interface + (options.duration ? "" : ", press Ctrl-C to stop"));

  std::size_t running = options.vehicle.ecus.size();
  bool clean = true;
  while (stop_requested == 0 && running > 0) {
    const Duration elapsed = steady_clock::now() - start;
    for (const auto& exit : runtime.poll()) {
      log(err, describe(exit));
      --running;
      clean = clean && crashes.caused(exit);
    }
    crashes.inject_due(elapsed, runtime, err);
    if (options.duration && elapsed >= *options.duration) {
      break;
    }
    std::this_thread::sleep_for(poll_interval);
  }

  for (const auto& exit : runtime.shutdown(grace_period)) {
    if (exit.status != ExitStatus{.signaled = false, .value = 0}) {
      log(err, describe(exit));
      clean = clean && crashes.caused(exit);
    }
  }
  return clean ? exit_success : exit_failure;
}

}  // namespace zerometal::cli
