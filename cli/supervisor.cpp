#include "supervisor.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <iomanip>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <utility>

#include "vehicle.hpp"
#include "zerometal/duration.hpp"
#include "zerometal/ecu_report.hpp"

namespace zerometal::cli {
namespace {

/// Writes one line in a single call, because the ECUs write to the same terminal.
void log(std::ostream& err, const std::string& message) { err << "zerometal: " + message + "\n"; }

std::string to_text(EcuId id) { return std::to_string(static_cast<unsigned int>(id)); }

std::string to_text(const ExitStatus& status) {
  return (status.signaled ? "ended by signal " : "exited with status ") + std::to_string(status.value);
}

/// Writes milliseconds, as the periods of ECUs are of that order.
std::string to_text(const DurationSummary& summary) {
  using Milliseconds = std::chrono::duration<double, std::milli>;
  constexpr int decimals = 3;
  std::ostringstream text;
  text << std::fixed << std::setprecision(decimals) << "p50 " << Milliseconds{summary.p50}.count()
       << " ms, p99 " << Milliseconds{summary.p99}.count() << " ms, max " << Milliseconds{summary.max}.count()
       << " ms";
  return text.str();
}

std::filesystem::path bundled_program(const std::string& name) {
  return std::filesystem::read_symlink("/proc/self/exe").parent_path() / ("zerometal-" + name);
}

std::string path_of(const EcuConfig& ecu) {
  if (!ecu.command.empty()) {
    return ecu.command.front();
  }
  return ecu.controller.empty() ? ecu.program : bundled_program(ecu.controller).string();
}

std::vector<std::string> arguments_for(const EcuConfig& ecu, const BootOptions& options) {
  if (!ecu.command.empty()) {
    return {ecu.command.begin() + 1, ecu.command.end()};
  }
  const auto& [vehicle, timeouts] = options.vehicle;
  std::vector<std::string> arguments{options.interface,
                                     "--name",
                                     ecu.name,
                                     "--startup-timeout",
                                     format_duration(timeouts.startup),
                                     "--heartbeat-timeout",
                                     format_duration(timeouts.heartbeat),
                                     "--control-fd",
                                     std::to_string(Runtime::ecu_message_fd)};
  if (ecu.id) {
    arguments.insert(arguments.end(), {"--id", to_text(*ecu.id)});
  }
  // The safety ECU watches every other one, and they watch it. A custom program is never the safety ECU.
  for (const auto& peer : vehicle) {
    if (peer.id &&
        (ecu.controller == ecus::safety_controller) != (peer.controller == ecus::safety_controller)) {
      arguments.insert(arguments.end(), {"--monitor", to_text(*peer.id)});
    }
  }
  if (!options.captures.empty()) {
    const auto file = std::filesystem::path{options.captures} / (ecu.name + ".capture");
    arguments.insert(arguments.end(), {"--capture", file.string()});
  }
  for (const auto& [target, fault] : options.faults) {
    if (target == ecu.name && fault.kind != FaultKind::crash) {
      arguments.insert(arguments.end(), {"--fault", format_fault(fault)});
    }
  }
  return arguments;
}

std::vector<Fault> faults_of(const std::string& ecu, const std::vector<EcuFault>& faults) {
  std::vector<Fault> result;
  for (const auto& entry : faults) {
    if (entry.ecu == ecu) {
      result.push_back(entry.fault);
    }
  }
  return result;
}

std::string list_faults(const std::vector<Fault>& faults, Duration now) {
  std::string text;
  for (const auto& fault : faults) {
    // A planned fault replaces an earlier one of the same kind when its time comes.
    if (std::ranges::any_of(faults, [&](const Fault& other) {
          return other.kind == fault.kind && other.time > fault.time && other.time <= now;
        })) {
      continue;
    }
    text += (text.empty() ? "" : ", ") + format_fault(fault) + (fault.time > now ? " (planned)" : "");
  }
  return text.empty() ? "none" : text;
}

}  // namespace

Supervisor::Supervisor(const BootOptions& options, std::ostream& err)
    : err_{&err},
      ecus_{[&] {
        std::vector<Ecu> ecus;
        ecus.reserve(options.vehicle.ecus.size());
        for (const auto& ecu : options.vehicle.ecus) {
          ecus.push_back({.config = ecu,
                          .executable = path_of(ecu),
                          .faults = faults_of(ecu.name, options.faults),
                          .exit = {},
                          .report = {},
                          .timing = {},
                          .forwarded = {}});
        }
        return ecus;
      }()},
      gateways_{gateways(options)},
      runtime_{processes(options)} {
  events_.push_back({.time = start_, .ecu = {}, .content = RunStarted{options.interface}});
  for (const auto& ecu : ecus_) {
    if (ecu.config.external) {
      continue;
    }
    events_.push_back({.time = start_,
                       .ecu = ecu.config.name,
                       .content = EcuStarted{.id = ecu.config.id,
                                             .program = ecu.executable,
                                             .process = runtime_.process_id(ecu.config.name)}});
  }
}

std::vector<EcuProcessSpec> Supervisor::gateways(const BootOptions& options) const {
  std::vector<EcuProcessSpec> result;
  for (std::size_t i = 0; i < ecus_.size(); ++i) {
    const auto& ecu = ecus_[i].config;
    if (ecu.interface.empty()) {
      continue;
    }
    // Different for each, so that a fault given to several ECUs does not hit the same frames of each.
    std::vector<std::string> arguments{
        ecu.interface, options.interface,     "--name",       ecu.name,
        "--seed",      std::to_string(i + 1), "--control-fd", std::to_string(Runtime::ecu_message_fd)};
    if (ecu.id) {
      arguments.insert(arguments.end(), {"--id", to_text(*ecu.id)});
    }
    for (const auto& fault : ecus_[i].faults) {
      if (fault.kind != FaultKind::crash) {
        arguments.insert(arguments.end(), {"--fault", format_fault(fault)});
      }
    }
    result.push_back({.name = ecu.name,
                      .executable = bundled_program("gateway").string(),
                      .arguments = std::move(arguments)});
  }
  return result;
}

void Supervisor::wait_for_gateways() {
  constexpr std::chrono::seconds limit{2};
  constexpr std::chrono::milliseconds poll_interval{1};
  const auto deadline = std::chrono::steady_clock::now() + limit;
  for (auto& ecu : ecus_) {
    while (!ecu.config.interface.empty() && !ecu.forwarded) {
      receive_reports(ecu, {});
      // It has said itself what is wrong.
      if (!gateways_.poll().empty() || std::chrono::steady_clock::now() >= deadline) {
        throw std::runtime_error{"the gateway between " + ecu.config.interface +
                                 " and the bus did not start"};
      }
      std::this_thread::sleep_for(poll_interval);
    }
  }
}

std::vector<EcuProcessSpec> Supervisor::processes(const BootOptions& options) {
  wait_for_gateways();
  std::vector<EcuProcessSpec> result;
  result.reserve(ecus_.size());
  for (const auto& ecu : ecus_) {
    if (ecu.config.external) {
      continue;
    }
    result.push_back({.name = ecu.config.name,
                      .executable = ecu.executable,
                      .arguments = arguments_for(ecu.config, options),
                      .has_messages = ecu.config.has_messages()});
  }
  return result;
}

void Supervisor::record_gateway_exits(const std::vector<EcuExit>& exits) {
  for (const auto& [name, status] : exits) {
    log(*err_, "the gateway of " + name + (status.signaled ? " was " : " ") + to_text(status) +
                   ", so the run is not valid");
    clean_ = false;
  }
}

void Supervisor::update(Duration now) {
  record_gateway_exits(gateways_.poll());
  const auto exits = runtime_.poll();
  for (const auto& exit : exits) {
    log(*err_, exit.name + (exit.status.signaled ? " was " : " ") + to_text(exit.status));
    record(exit);
    clean_ = clean_ && crashed_on_purpose(*find(exit.name));
  }
  for (auto& ecu : ecus_) {
    receive_reports(ecu, now);
    const bool crash_due = std::ranges::any_of(
        ecu.faults, [&](const Fault& fault) { return fault.kind == FaultKind::crash && fault.time <= now; });
    if (crash_due && !ecu.crash_injected && !ecu.exit) {
      crash(ecu);
    }
  }
  for (const auto& exit : exits) {
    record_timing(*find(exit.name));
  }
}

bool Supervisor::any_running() const {
  return std::ranges::all_of(ecus_, [](const Ecu& ecu) { return ecu.config.external; }) ||
         std::ranges::any_of(ecus_, [](const Ecu& ecu) { return !ecu.config.external && !ecu.exit; });
}

std::optional<std::string> Supervisor::describe(std::string_view name, Duration now) const {
  const auto ecu = std::ranges::find_if(ecus_, [&](const Ecu& entry) { return entry.config.name == name; });
  if (ecu == ecus_.end()) {
    return std::nullopt;
  }
  const auto& [config, executable, faults, crash_injected, exit, report, timing, forwarded] = *ecu;
  std::ostringstream text;
  text << "Id:                " << (config.id ? to_text(*config.id) : "none");
  if (!config.external) {
    text << "\nProgram:           " << executable;
  }
  if (forwarded) {
    text << "\nInterface:         " << config.interface << "\nFrames:            " << forwarded->from_ecu
         << " from it, " << forwarded->to_ecu << " to it, " << forwarded->lost << " lost, "
         << forwarded->unsupported << " not supported";
  }
  text << "\nProcess:           ";
  if (config.external) {
    text << "external, not started by boot";
  } else if (exit) {
    text << to_text(*exit);
  } else {
    text << "running, " << runtime_.process_id(name);
  }
  if (!config.has_messages()) {
    text << (forwarded ? "\nFaults:            " + list_faults(faults, now) : "") << '\n';
    return text.str();
  }
  text << "\nMissed deadlines:  ";
  if (report) {
    const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(now - report->time);
    text << report->missed_deadlines << ", reported " << age.count() << " ms ago";
  } else {
    text << "not reported";
  }
  text << "\nCycles:            ";
  if (timing) {
    text << timing->cycles << "\nStart delay:       " << to_text(timing->start_delay)
         << "\nDuration:          " << to_text(timing->duration);
  } else {
    text << "not reported";
  }
  text << "\nFaults:            " << list_faults(faults, now) << '\n';
  return text.str();
}

std::optional<std::string> Supervisor::inject(std::string_view name, Fault fault, Duration now) {
  auto* const ecu = find(name);
  if (ecu == nullptr) {
    return "no ECU is called " + std::string{name};
  }
  if (auto reason = reason_against(fault.kind, ecu->config)) {
    return reason;
  }
  if (ecu->exit) {
    return ecu->config.name + " is not running";
  }
  // Written with the time, of which whole milliseconds are kept and zero is not valid.
  fault.time = std::max<Duration>(now, std::chrono::milliseconds{1});
  if (fault.kind == FaultKind::crash) {
    crash(*ecu);
  } else if (!(ecu->config.has_messages() ? runtime_ : gateways_)
                  .send(name, "fault " + format_fault(fault))) {
    return ecu->config.name + " does not accept faults at the moment";
  }
  std::erase_if(ecu->faults,
                [&](const Fault& other) { return other.kind == fault.kind && other.time <= fault.time; });
  ecu->faults.push_back(fault);
  return std::nullopt;
}

bool Supervisor::shutdown() {
  constexpr std::chrono::seconds grace_period{1};
  const auto exits = runtime_.shutdown(grace_period);
  for (const auto& exit : exits) {
    // A program that does not know ZeroMetal need not handle the signal that asks it to stop.
    const bool stopped_cleanly = exit.status == ExitStatus{.signaled = false, .value = 0} ||
                                 (!find(exit.name)->config.command.empty() &&
                                  exit.status == ExitStatus{.signaled = true, .value = SIGTERM});
    if (!stopped_cleanly) {
      log(*err_, exit.name + (exit.status.signaled ? " was " : " ") + to_text(exit.status));
    }
    record(exit);
    clean_ = clean_ && (stopped_cleanly || crashed_on_purpose(*find(exit.name)));
  }
  auto gateway_exits = gateways_.shutdown(grace_period);
  std::erase_if(gateway_exits,
                [](const EcuExit& exit) { return exit.status == ExitStatus{.signaled = false, .value = 0}; });
  record_gateway_exits(gateway_exits);
  for (auto& ecu : ecus_) {
    receive_reports(ecu, {});
    if (!evaluate_gateway(ecu)) {
      clean_ = false;
    }
  }
  for (const auto& exit : exits) {
    record_timing(*find(exit.name));
  }
  events_.push_back({.time = log_time_now(), .ecu = {}, .content = RunEnded{clean_}});
  return clean_;
}

bool Supervisor::evaluate_gateway(const Ecu& ecu) {
  if (!ecu.forwarded) {
    return true;
  }
  const auto& frames = *ecu.forwarded;
  const auto& name = ecu.config.name;
  events_.push_back({.time = log_time_now(), .ecu = name, .content = frames});
  const auto reject = [&](const std::string& problem) { log(*err_, problem + ", so the run is not valid"); };
  if (frames.lost > 0) {
    reject("the gateway of " + name + " lost " + std::to_string(frames.lost) + " frames");
  }
  if (frames.unsupported > 0) {
    reject(name + " sent " + std::to_string(frames.unsupported) +
           " extended, remote or CAN FD frames, which are not supported");
  }
  const bool silent = frames.from_ecu == 0 && frames.unsupported == 0 && !ecu.config.command.empty();
  if (silent) {
    reject(name + " never sent a frame");
  }
  return frames.lost == 0 && frames.unsupported == 0 && !silent;
}

std::vector<Event> Supervisor::take_events() { return std::exchange(events_, {}); }

Supervisor::Ecu* Supervisor::find(std::string_view name) {
  const auto ecu = std::ranges::find_if(ecus_, [&](const Ecu& entry) { return entry.config.name == name; });
  return ecu == ecus_.end() ? nullptr : &*ecu;
}

void Supervisor::crash(Ecu& ecu) {
  log(*err_, "injecting a crash of " + ecu.config.name);
  events_.push_back({.time = log_time_now(),
                     .ecu = ecu.config.name,
                     .content = Fault{.kind = FaultKind::crash, .time = {}}});
  runtime_.signal(ecu.config.name, SIGKILL);
  ecu.crash_injected = true;
}

void Supervisor::record(const EcuExit& exit) {
  find(exit.name)->exit = exit.status;
  events_.push_back({.time = log_time_now(), .ecu = exit.name, .content = exit.status});
}

bool Supervisor::crashed_on_purpose(const Ecu& ecu) {
  return ecu.crash_injected && ecu.exit == ExitStatus{.signaled = true, .value = SIGKILL};
}

void Supervisor::receive_reports(Ecu& ecu, Duration now) {
  const auto& name = ecu.config.name;
  if (!ecu.config.has_messages() && ecu.config.interface.empty()) {
    return;  // There is no connection to it but the bus.
  }
  auto& source = ecu.config.has_messages() ? runtime_ : gateways_;
  for (auto message = source.receive(name); message; message = source.receive(name)) {
    const auto report = parse_report(*message);
    if (!report) {
      continue;
    }
    if (const auto* const state = std::get_if<EcuState>(&report->content)) {
      events_.push_back({.time = report->time, .ecu = name, .content = *state});
    } else if (const auto* const fault = std::get_if<Fault>(&report->content)) {
      events_.push_back({.time = report->time, .ecu = name, .content = *fault});
    } else if (const auto* const missed = std::get_if<MissedDeadlines>(&report->content)) {
      const auto before = ecu.report ? ecu.report->missed_deadlines : 0;
      if (missed->total > before) {
        events_.push_back(
            {.time = report->time,
             .ecu = name,
             .content = DeadlinesMissed{.count = missed->total - before, .total = missed->total}});
      }
      ecu.report = {.missed_deadlines = missed->total, .time = now};
    } else if (const auto* const timing = std::get_if<CycleTiming>(&report->content)) {
      ecu.timing = *timing;
    } else if (const auto* const forwarded = std::get_if<ForwardedFrames>(&report->content)) {
      ecu.forwarded = *forwarded;
    }
  }
}

void Supervisor::record_timing(const Ecu& ecu) {
  if (ecu.timing) {
    events_.push_back({.time = log_time_now(), .ecu = ecu.config.name, .content = *ecu.timing});
  }
}

}  // namespace zerometal::cli
