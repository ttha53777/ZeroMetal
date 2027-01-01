#include <cerrno>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <ostream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "cli.hpp"
#include "commands.hpp"
#include "vehicle.hpp"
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

std::vector<EcuProcessSpec> vehicle_processes(const std::string& interface) {
  const auto directory = std::filesystem::read_symlink("/proc/self/exe").parent_path();
  std::vector<EcuProcessSpec> processes;
  for (const auto& ecu : ecus::vehicle) {
    const std::string name{ecu.name};
    processes.push_back(
        {.name = name, .executable = directory / ("zerometal-" + name), .arguments = {interface}});
  }
  return processes;
}

}  // namespace

int boot(const std::string& interface, std::optional<Duration> duration, std::ostream& err) {
  using std::chrono::steady_clock;
  constexpr std::chrono::milliseconds poll_interval{10};
  constexpr std::chrono::seconds grace_period{1};

  // The heartbeats of a second vehicle would hide the loss of an ECU.
  if (has_ecus(interface)) {
    log(err, "ECUs are already running on " + interface);
    return exit_failure;
  }

  if (std::signal(SIGINT, request_stop) == SIG_ERR || std::signal(SIGTERM, request_stop) == SIG_ERR) {
    throw std::system_error{errno, std::system_category(), "cannot install signal handlers"};
  }

  Runtime runtime{vehicle_processes(interface)};
  const auto start = steady_clock::now();
  log(err, "running on " + interface + (duration ? "" : ", press Ctrl-C to stop"));

  std::size_t running = ecus::vehicle.size();
  bool clean = true;
  while (stop_requested == 0 && running > 0 && (!duration || steady_clock::now() - start < *duration)) {
    for (const auto& exit : runtime.poll()) {
      log(err, describe(exit));
      --running;
      clean = false;
    }
    std::this_thread::sleep_for(poll_interval);
  }

  for (const auto& exit : runtime.shutdown(grace_period)) {
    if (exit.status != ExitStatus{.signaled = false, .value = 0}) {
      log(err, describe(exit));
      clean = false;
    }
  }
  return clean ? exit_success : exit_failure;
}

}  // namespace zerometal::cli
