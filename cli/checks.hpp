#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "event.hpp"
#include "vehicle_config.hpp"
#include "zerometal/can_frame.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/log_time.hpp"

namespace zerometal::cli {

enum class CheckKind : std::uint8_t {
  safe_state_within,  ///< After the first fault, every ECU enters its safe state in time.
  stops_within,       ///< The vehicle stops in a distance, counted from when the driver brakes.
  stays_operational,  ///< Every ECU becomes operational and stays so.
  frame_within,       ///< A matching frame appears in time after the first fault, and none before it.
  no_frame,           ///< No matching frame appears.
};

/// Something that must be true of a run. See docs/configuration.md.
struct Check {
  std::string text;  ///< As it was written.
  CheckKind kind;
  Duration time{};             ///< For safe_state_within and frame_within.
  std::uint32_t distance = 0;  ///< For stops_within, in millimetres.
  /// For frame_within and no_frame, see matches(). GCC warns where it is left out without a default.
  CanFrame pattern{};  // NOLINT(readability-redundant-member-init)

  friend bool operator==(const Check&, const Check&) = default;
};

/// Whether a check is about the states of the ECUs.
[[nodiscard]] bool is_about_states(CheckKind kind);

/// Whether a check is about the frames on the bus.
[[nodiscard]] bool is_about_frames(CheckKind kind);

/// Whether a frame has the identifier of the pattern and begins with its data.
[[nodiscard]] bool matches(const CanFrame& frame, const CanFrame& pattern);

/// Writes a pattern as `081#3081`, or as `081` if it has no data.
[[nodiscard]] std::string format_pattern(const CanFrame& pattern);

/// Parses `safe-state-within=<time>`, `stops-within=<metres>m`, such as `12.5m`, `stays-operational`,
/// `frame-within=<pattern>@<time>` or `no-frame=<pattern>`.
[[nodiscard]] std::optional<Check> parse_check(std::string_view text);

struct CheckResult {
  bool passed;
  bool inconclusive = false;  ///< It did not pass, but the machine may be the reason.
  std::string detail;         ///< What was observed, or what is missing.
};

/// Evaluates checks from the events of a run, which may arrive in any order. Keeps a fixed amount of data per
/// ECU and pattern, however long the run.
class CheckMonitor {
 public:
  explicit CheckMonitor(const VehicleConfig& vehicle);

  void observe(const Event& event);

  /// The result if the run ended now. If the machine stalled, a check that fails is inconclusive. If the
  /// clock was set, so is every check that compares times.
  [[nodiscard]] CheckResult evaluate(const Check& check) const;

 private:
  struct Ecu {
    std::string name;
    bool has_safe_state;  ///< False for the plant, which is not a controller of the vehicle.
    std::optional<LogTime> operational;
    std::optional<LogTime> safe_state;
    std::optional<LogTime> ended;
  };

  /// Without regard to the machine.
  [[nodiscard]] CheckResult measure(const Check& check) const;
  [[nodiscard]] CheckResult reaches_safe_state(Duration limit) const;
  struct Match {
    CanFrame pattern;
    CanFrame frame;
    LogTime time;
  };

  [[nodiscard]] CheckResult frame_appears(const Check& check) const;
  [[nodiscard]] CheckResult frame_is_absent(const Check& check) const;
  /// The first match of a pattern, or null.
  [[nodiscard]] const Match* find_match(const CanFrame& pattern) const;
  [[nodiscard]] CheckResult stops(std::uint32_t limit) const;
  [[nodiscard]] CheckResult stays_operational() const;

  std::vector<Ecu> ecus_;
  std::optional<LogTime> first_fault_;
  std::optional<VehicleStopped> stop_;
  std::vector<Match> matches_;
  std::uint64_t missed_frames_ = 0;
  bool stalled_ = false;
  bool clock_changed_ = false;
};

}  // namespace zerometal::cli
