// Measures message latency, scheduling jitter and fault detection latency on a CAN interface. The
// method and its limits are described in docs/measurements.md.

#include <sys/utsname.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <future>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "summary.hpp"
#include "vehicle.hpp"
#include "zerometal/periodic_schedule.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/runtime.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;
using benchmarks::summarize;

constexpr auto grace_period = 1s;
constexpr auto time_limit = 5s;

struct SampleCounts {
  std::size_t messages;
  std::size_t cycles;
  std::size_t faults;
};
constexpr SampleCounts full{.messages = 10'000, .cycles = 2'000, .faults = 200};
constexpr SampleCounts quick{.messages = 100, .cycles = 50, .faults = 2};

TimePoint monotonic_now() { return std::chrono::steady_clock::now(); }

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

/// Waits until every ECU reports that it is operational.
void wait_until_operational(SocketCanTransport& bus) {
  std::map<EcuId, EcuState> states;
  const auto deadline = monotonic_now() + time_limit;
  while (monotonic_now() < deadline) {
    const auto frame = bus.receive();
    if (!frame) {
      std::this_thread::sleep_for(1ms);
      continue;
    }
    if (const auto heartbeat = decode_heartbeat(*frame)) {
      states[heartbeat->sender] = heartbeat->state;
    }
    std::size_t operational = 0;
    for (const auto& [ecu, state] : states) {
      operational += state == EcuState::operational ? 1U : 0U;
    }
    if (operational == ecus::vehicle.size()) {
      return;
    }
  }
  throw std::runtime_error{"the vehicle did not become operational"};
}

// Message latency

constexpr std::uint32_t latency_frame_id = 0x200;  // Not used by the protocol.

CanFrame timestamped_frame() {
  const auto now = std::bit_cast<std::array<std::byte, 8>>(monotonic_now());
  const auto frame = CanFrame::create(latency_frame_id, now);
  if (!frame) {
    throw std::logic_error{"a timestamp does not fit a CAN frame"};
  }
  return *frame;
}

/// Polls without sleeping until `count` frames have arrived or none has for a second.
std::vector<Duration> receive_latencies(SocketCanTransport& transport, std::size_t count) {
  std::vector<Duration> latencies;
  latencies.reserve(count);
  auto last_arrival = monotonic_now();
  while (latencies.size() < count && monotonic_now() - last_arrival < 1s) {
    const auto frame = transport.receive();
    const auto now = monotonic_now();
    if (!frame || frame->id() != latency_frame_id) {
      continue;
    }
    std::array<std::byte, 8> sent{};
    std::ranges::copy(frame->data(), sent.begin());
    latencies.push_back(now - std::bit_cast<TimePoint>(sent));
    last_arrival = now;
  }
  return latencies;
}

std::vector<Duration> measure_message_latency(const std::string& from, const std::string& to,
                                              std::size_t count) {
  SocketCanTransport sender{from};
  SocketCanTransport receiver{to};
  auto latencies = std::async(std::launch::async, [&] { return receive_latencies(receiver, count); });
  for (std::size_t i = 0; i < count; ++i) {
    if (!sender.send(timestamped_frame())) {
      throw std::runtime_error{"the bus is congested"};
    }
    std::this_thread::sleep_for(1ms);
  }
  return latencies.get();
}

/// The latency from one ECU to another if both have a gateway, and so an interface of their own.
std::vector<Duration> measure_gateway_latency(const std::string& bus, const std::string& from,
                                              const std::string& to, std::size_t count) {
  const auto gateway = std::filesystem::read_symlink("/proc/self/exe").parent_path() / "zerometal-gateway";
  SocketCanTransport probe_sender{from};
  SocketCanTransport probe_receiver{to};
  Runtime runtime{{{.name = "from", .executable = gateway, .arguments = {from, bus}},
                   {.name = "to", .executable = gateway, .arguments = {to, bus}}}};
  const auto deadline = monotonic_now() + time_limit;
  while (!probe_receiver.receive()) {
    if (monotonic_now() >= deadline || !probe_sender.send(CanFrame{})) {
      throw std::runtime_error{"the gateways do not forward"};
    }
    std::this_thread::sleep_for(1ms);
  }
  auto latencies = measure_message_latency(from, to, count);
  runtime.shutdown(grace_period);
  return latencies;
}

// Scheduling jitter

/// Runs the same loop as ecu_main, with no work in it, next to a running vehicle.
std::vector<Duration> measure_jitter(const std::string& interface, std::size_t count) {
  SocketCanTransport bus{interface};
  Runtime runtime{vehicle_processes(interface)};
  wait_until_operational(bus);

  std::vector<Duration> lateness;
  lateness.reserve(count);
  PeriodicSchedule schedule{monotonic_now(), 10ms};
  for (std::size_t i = 0; i < count; ++i) {
    const auto due = schedule.next(monotonic_now());
    std::this_thread::sleep_until(due);
    lateness.push_back(monotonic_now() - due);
  }
  runtime.shutdown(grace_period);
  return lateness;
}

// Fault detection latency

/// Returns when a safe-state request is received, or nullopt if none is before `deadline`.
std::optional<TimePoint> wait_for_request(SocketCanTransport& bus, TimePoint deadline) {
  for (auto now = monotonic_now(); now < deadline; now = monotonic_now()) {
    const auto frame = bus.receive();
    if (!frame) {
      std::this_thread::sleep_for(100us);
    } else if (decode_safe_state_request(*frame)) {
      return monotonic_now();
    }
  }
  return std::nullopt;
}

struct DetectionResult {
  std::vector<Duration> latencies;
  std::size_t false_alarms = 0;  ///< Trials with a request before the fault, which are not measured.
};

DetectionResult measure_detection(const std::string& interface, std::size_t count) {
  // Spreads the fault evenly over the heartbeat period; a fixed seed repeats the same delays.
  std::minstd_rand random{1};  // NOLINT(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
  std::uniform_int_distribution<std::int64_t> delay_us{100'000, 120'000};

  DetectionResult result;
  for (std::size_t i = 0; i < count; ++i) {
    SocketCanTransport bus{interface};
    Runtime runtime{vehicle_processes(interface)};
    wait_until_operational(bus);
    if (wait_for_request(bus, monotonic_now() + std::chrono::microseconds{delay_us(random)})) {
      ++result.false_alarms;
      continue;
    }
    const auto injected = monotonic_now();
    runtime.signal("braking", SIGKILL);
    const auto requested = wait_for_request(bus, injected + time_limit);
    if (!requested) {
      throw std::runtime_error{"the fault was not detected"};
    }
    result.latencies.push_back(*requested - injected);
    runtime.shutdown(grace_period);
  }
  return result;
}

void print_environment() {
  utsname system{};
  if (::uname(&system) != 0) {
    throw std::runtime_error{"cannot read the kernel version"};
  }
  std::cout << "Kernel: " << std::data(system.sysname) << ' ' << std::data(system.release) << ' '
            << std::data(system.machine) << "\nCPUs: " << std::thread::hardware_concurrency()
            << "\nBuild: " << ZEROMETAL_BUILD_TYPE << ", compiler " << __VERSION__ << "\n\n"
            << "| Measurement (ms)        |     p50 |     p99 |     max | samples |\n"
            << "|-------------------------|---------|---------|---------|---------|\n";
}

void print_row(std::string_view name, const std::vector<Duration>& samples) {
  const auto summary = summarize(samples);
  std::cout << "| " << std::left << std::setw(23) << name << std::right << std::fixed << std::setprecision(3);
  for (const auto value : {summary.p50, summary.p99, summary.max}) {
    std::cout << " | " << std::setw(7) << std::chrono::duration<double, std::milli>{value}.count();
  }
  std::cout << " | " << std::setw(7) << summary.count << " |\n" << std::flush;
}

/// Measures the latency through gateways only if there are two more interfaces for it.
void measure(const std::string& interface, const std::vector<std::string>& ecu_interfaces,
             const SampleCounts& counts) {
  print_environment();
  const auto latencies = measure_message_latency(interface, interface, counts.messages);
  print_row("Message latency", latencies);
  auto lost = counts.messages - latencies.size();
  if (!ecu_interfaces.empty()) {
    const auto forwarded =
        measure_gateway_latency(interface, ecu_interfaces.at(0), ecu_interfaces.at(1), counts.messages);
    print_row("Through two gateways", forwarded);
    lost += counts.messages - forwarded.size();
  }
  print_row("Scheduling jitter", measure_jitter(interface, counts.cycles));
  const auto detection = measure_detection(interface, counts.faults);
  print_row("Fault detection latency", detection.latencies);
  std::cout << "\nMessages lost: " << lost << "\nFalse alarms before the fault: " << detection.false_alarms
            << '\n';
}

}  // namespace

int main(int argc, char** argv) {
  try {
    const std::span arguments{argv, static_cast<std::size_t>(argc)};
    std::vector<std::string> interfaces(arguments.begin() + 1, arguments.end());
    const bool is_quick = !interfaces.empty() && interfaces.back() == "--quick";
    if (is_quick) {
      interfaces.pop_back();
    }
    constexpr std::size_t with_gateways = 3;
    if (interfaces.size() != 1 && interfaces.size() != with_gateways) {
      std::cerr << "Usage: zerometal-measure <can-interface> [<interface of an ECU> <interface of another>]\n"
                   "                         [--quick]\n";
      return 2;
    }
    measure(interfaces.front(), {interfaces.begin() + 1, interfaces.end()}, is_quick ? quick : full);
    return 0;
  } catch (const std::exception& error) {
    std::fputs("zerometal-measure: ", stderr);
    std::fputs(error.what(), stderr);
    std::fputc('\n', stderr);
    return 1;
  }
}
