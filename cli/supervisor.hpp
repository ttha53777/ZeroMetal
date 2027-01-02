#pragma once

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "boot_options.hpp"
#include "event.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/ecu_report.hpp"
#include "zerometal/log_time.hpp"
#include "zerometal/runtime.hpp"

namespace zerometal::cli {

/// Runs the ECUs of a vehicle, except external ones, and the gateways of those that have an interface of
/// their own, and injects faults into them. Times are since the start. Available on Linux only.
class Supervisor {
 public:
  /// Starts every gateway, waits until they are ready, and then starts every ECU that is not external.
  /// Reports events to `err`, which must outlive this object. Throws if something cannot be started.
  Supervisor(const BootOptions& options, std::ostream& err);

  /// Records ECUs that ended and what the others report, and injects the crashes that are due.
  void update(Duration now);

  /// Whether any ECU that was started is still running, or any gateway if every ECU is external.
  [[nodiscard]] bool any_running() const;

  /// Describes an ECU for the user, one property per line. Returns nullopt if there is none with that name.
  [[nodiscard]] std::optional<std::string> describe(std::string_view name, Duration now) const;

  /// Injects a fault at once; `fault.time` is ignored. Returns the reason if that is not possible.
  [[nodiscard]] std::optional<std::string> inject(std::string_view name, Fault fault, Duration now);

  /// Stops every ECU, and then the gateways. Returns false if one had ended before it was asked to or did not
  /// stop cleanly, apart from injected crashes, or if a gateway shows that the run cannot be trusted: it lost
  /// frames or could not pass them on, or never received one from an ECU started with a command.
  [[nodiscard]] bool shutdown();

  /// Returns what has happened since the last call.
  [[nodiscard]] std::vector<Event> take_events();

 private:
  struct Report {
    std::uint64_t missed_deadlines;
    Duration time;
  };

  struct Ecu {
    EcuConfig config;
    std::string executable;     ///< Empty if external.
    std::vector<Fault> faults;  ///< Injected and planned; at most one of each kind, and one planned.
    bool crash_injected = false;
    std::optional<ExitStatus> exit;
    std::optional<Report> report;
    std::optional<CycleTiming> timing;         ///< The last that it reported.
    std::optional<ForwardedFrames> forwarded;  ///< The last that its gateway reported.
  };

  [[nodiscard]] std::vector<EcuProcessSpec> gateways(const BootOptions& options) const;
  /// Waits until the gateways are ready, so that they miss nothing that the processes send.
  [[nodiscard]] std::vector<EcuProcessSpec> processes(const BootOptions& options);
  void wait_for_gateways();
  void record_gateway_exits(const std::vector<EcuExit>& exits);
  /// Records what the gateway of an ECU has forwarded. Returns whether the run can be trusted.
  [[nodiscard]] bool evaluate_gateway(const Ecu& ecu);
  [[nodiscard]] Ecu* find(std::string_view name);
  void crash(Ecu& ecu);
  void record(const EcuExit& exit);
  [[nodiscard]] static bool crashed_on_purpose(const Ecu& ecu);
  void receive_reports(Ecu& ecu, Duration now);

  /// Adds the event with the timing of an ECU that has ended and whose reports have been received.
  void record_timing(const Ecu& ecu);

  std::ostream* err_;
  std::vector<Ecu> ecus_;
  std::vector<Event> events_;
  LogTime start_ = log_time_now();  ///< Just before anything is started, which is the next step.
  Runtime gateways_;                ///< Each has the name of its ECU.
  Runtime runtime_;
  bool clean_ = true;
};

}  // namespace zerometal::cli
