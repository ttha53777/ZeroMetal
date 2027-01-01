#pragma once

#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "boot_options.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/ecu_report.hpp"
#include "zerometal/runtime.hpp"

namespace zerometal::cli {

/// Runs the ECUs of a vehicle and injects faults into them. Times are since the start. Available on Linux
/// only.
class Supervisor {
 public:
  /// Starts every ECU. Reports events to `err`, which must outlive this object.
  Supervisor(const BootOptions& options, std::ostream& err);

  /// Records ECUs that ended and what the others report, and injects the crashes that are due.
  void update(Duration now);

  [[nodiscard]] bool any_running() const;

  /// Describes an ECU for the user, one property per line. Returns nullopt if there is none with that name.
  [[nodiscard]] std::optional<std::string> describe(std::string_view name, Duration now) const;

  /// Injects a fault at once; `fault.time` is ignored. Returns the reason if that is not possible.
  [[nodiscard]] std::optional<std::string> inject(std::string_view name, Fault fault, Duration now);

  /// Stops every ECU. Returns false if one had ended before it was asked to, or did not stop cleanly. A crash
  /// that was injected does not count.
  [[nodiscard]] bool shutdown();

 private:
  struct Report {
    EcuReport content;
    Duration time;
  };

  struct Ecu {
    EcuConfig config;
    std::string executable;
    std::vector<Fault> faults;  ///< Injected and planned; at most one of each kind, and one planned.
    bool crash_injected = false;
    std::optional<ExitStatus> exit;
    std::optional<Report> report;
  };

  [[nodiscard]] std::vector<EcuProcessSpec> processes(const BootOptions& options) const;
  [[nodiscard]] Ecu* find(std::string_view name);
  void crash(Ecu& ecu);
  void record(const EcuExit& exit);

  std::ostream* err_;
  std::vector<Ecu> ecus_;
  Runtime runtime_;
  bool clean_ = true;
};

}  // namespace zerometal::cli
