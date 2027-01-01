#include "zerometal/runtime.hpp"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <stdexcept>
#include <thread>

namespace zerometal {

Runtime::Runtime(const std::vector<EcuProcessSpec>& ecus) {
  ecus_.reserve(ecus.size());
  for (const auto& spec : ecus) {
    if (std::ranges::find(ecus_, spec.name, &Ecu::name) != ecus_.end()) {
      throw std::invalid_argument{"Runtime: duplicate ECU " + spec.name};
    }
    ecus_.push_back({.name = spec.name, .process = ChildProcess{spec.executable, spec.arguments}});
  }
}

std::vector<EcuExit> Runtime::poll() {
  std::vector<EcuExit> exits;
  collect(exits);
  return exits;
}

void Runtime::signal(std::string_view name, int number) {
  const auto ecu = std::ranges::find(ecus_, name, &Ecu::name);
  if (ecu == ecus_.end()) {
    throw std::invalid_argument{"Runtime: no ECU named " + std::string{name}};
  }
  ecu->process.signal(number);
}

std::vector<EcuExit> Runtime::shutdown(Duration grace_period) {
  constexpr std::chrono::milliseconds poll_interval{1};
  const auto deadline = std::chrono::steady_clock::now() + grace_period;
  std::vector<EcuExit> exits;
  bool killed = false;

  signal_all(SIGTERM);
  while (collect(exits)) {
    if (!killed && std::chrono::steady_clock::now() >= deadline) {
      signal_all(SIGKILL);
      killed = true;
    }
    std::this_thread::sleep_for(poll_interval);
  }
  return exits;
}

bool Runtime::collect(std::vector<EcuExit>& exits) {
  bool any_running = false;
  for (auto& ecu : ecus_) {
    const auto status = ecu.process.poll();
    if (!status) {
      any_running = true;
    } else if (!ecu.exit_reported) {
      ecu.exit_reported = true;
      exits.push_back({.name = ecu.name, .status = *status});
    }
  }
  return any_running;
}

void Runtime::signal_all(int number) {
  for (auto& ecu : ecus_) {
    ecu.process.signal(number);
  }
}

}  // namespace zerometal
