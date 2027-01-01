#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "event.hpp"
#include "vehicle_config.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/log_time.hpp"

namespace zerometal::cli {

enum class CheckKind : std::uint8_t {
  safe_state_within,  ///< After the first fault, every ECU enters its safe state in time.
  stops_within,       ///< The vehicle stops in a distance, counted from when the driver brakes.
  stays_operational,  ///< Every ECU becomes operational and stays so.
};

/// Something that must be true of a run. See docs/configuration.md.
struct Check {
  std::string text;  ///< As it was written.
  CheckKind kind;
  Duration time{};             ///< For safe_state_within.
  std::uint32_t distance = 0;  ///< For stops_within, in millimetres.

  friend bool operator==(const Check&, const Check&) = default;
};

/// Parses `safe-state-within=<time>`, `stops-within=<metres>m`, such as `12.5m`, or `stays-operational`.
[[nodiscard]] std::optional<Check> parse_check(std::string_view text);

struct CheckResult {
  bool passed;
  std::string detail;  ///< What was observed, or what is missing.
};

/// Evaluates checks from the events of a run, which may arrive in any order. Keeps a fixed amount of data per
/// ECU, however long the run.
class CheckMonitor {
 public:
  explicit CheckMonitor(const VehicleConfig& vehicle);

  void observe(const Event& event);

  /// The result if the run ended now.
  [[nodiscard]] CheckResult evaluate(const Check& check) const;

 private:
  struct Ecu {
    std::string name;
    bool has_safe_state;  ///< False for the plant, which is not a controller of the vehicle.
    std::optional<LogTime> operational;
    std::optional<LogTime> safe_state;
    std::optional<LogTime> ended;
  };

  [[nodiscard]] CheckResult reaches_safe_state(Duration limit) const;
  [[nodiscard]] CheckResult stops(std::uint32_t limit) const;
  [[nodiscard]] CheckResult stays_operational() const;

  std::vector<Ecu> ecus_;
  std::optional<LogTime> first_fault_;
  std::optional<VehicleStopped> stop_;
};

}  // namespace zerometal::cli
