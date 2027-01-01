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

/// Runs the ECUs of a vehicle, except external ones, and injects faults into them. Times are since the start.
/// Available on Linux only.
class Supervisor {
 public:
  /// Starts every ECU that is not external. Reports events to `err`, which must outlive this object.
  Supervisor(const BootOptions& options, std::ostream& err);

  /// Records ECUs that ended and what the others report, and injects the crashes that are due.
  void update(Duration now);

  /// Whether any ECU that was started is still running.
  [[nodiscard]] bool any_running() const;

  /// Describes an ECU for the user, one property per line. Returns nullopt if there is none with that name.
  [[nodiscard]] std::optional<std::string> describe(std::string_view name, Duration now) const;

  /// Injects a fault at once; `fault.time` is ignored. Returns the reason if that is not possible.
  [[nodiscard]] std::optional<std::string> inject(std::string_view name, Fault fault, Duration now);

  /// Stops every ECU. Returns false if one had ended before it was asked to, or did not stop cleanly. A crash
  /// that was injected does not count.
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
    std::optional<CycleTiming> timing;  ///< The last that it reported.
  };

  [[nodiscard]] std::vector<EcuProcessSpec> processes(const BootOptions& options) const;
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
  LogTime start_ = log_time_now();  ///< Just before the ECUs are started, which is the next step.
  Runtime runtime_;
  bool clean_ = true;
};

}  // namespace zerometal::cli
