#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "zerometal/clock.hpp"
#include "zerometal/ecu_id.hpp"
#include "zerometal/observed_time.hpp"
#include "zerometal/safety_fault.hpp"

namespace zerometal {

enum class SafetyState : std::uint8_t {
  init,                  ///< Waiting for every monitored ECU to be alive.
  nominal,               ///< Every monitored ECU is alive.
  safe_state_requested,  ///< A fault was detected. Never left.
};

struct SafetyTimeouts {
  Duration startup;    ///< Time allowed from start until every ECU is alive.
  Duration heartbeat;  ///< Silence after which an ECU is no longer alive.
  /// The most that the time between two calls may count towards a timeout, so that a pause of the
  /// caller is not taken for silence. See ObservedTime. Unlimited by default.
  Duration max_step = Duration::max();
};

struct SafetyFault {
  SafetyFaultKind kind;
  EcuId ecu;  ///< An ECU never heard from if there is one, otherwise the one silent the longest.
  TimePoint detected_at;

  friend bool operator==(const SafetyFault&, const SafetyFault&) = default;
};

/// Decides from heartbeats and elapsed time when a simulated safe state must be requested.
///
/// Performs no I/O and reads no clock: callers pass the current time, which must not decrease
/// between calls. A timeout expires at the instant the elapsed time, as limited by `max_step`, reaches
/// it. For simulation and
/// testing only.
class SafetyStateMachine {
 public:
  /// Throws std::invalid_argument if `monitored` is empty or has duplicates, or if a timeout is not
  /// positive.
  SafetyStateMachine(std::span<const EcuId> monitored, SafetyTimeouts timeouts, TimePoint start);

  /// Records a heartbeat. Timeouts that expired by `now` are applied first, so a late heartbeat
  /// cannot hide a gap. Heartbeats from ECUs that are not monitored count only as elapsed time.
  SafetyState on_heartbeat(EcuId ecu, TimePoint now);

  /// Applies timeouts that expired by `now`. Call periodically; detection is as late as this call.
  SafetyState update(TimePoint now);

  [[nodiscard]] SafetyState state() const noexcept { return state_; }

  /// The fault that caused the request; empty unless the state is safe_state_requested.
  [[nodiscard]] const std::optional<SafetyFault>& fault() const noexcept { return fault_; }

 private:
  struct Peer {
    EcuId ecu{};
    std::optional<TimePoint> last_heartbeat;  ///< In observed time.
  };

  /// Applies timeouts that expired by `observed_now`; `now` is recorded in the fault.
  void apply_timeouts(TimePoint observed_now, TimePoint now);
  [[nodiscard]] const Peer& most_overdue() const;
  void request_safe_state(SafetyFaultKind kind, TimePoint now);

  std::vector<Peer> peers_;
  SafetyTimeouts timeouts_;
  TimePoint start_;
  ObservedTime observed_time_;
  SafetyState state_ = SafetyState::init;
  std::optional<SafetyFault> fault_;
};

}  // namespace zerometal
