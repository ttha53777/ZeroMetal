#pragma once

#include <cstdint>
#include <functional>
#include <optional>

#include "zerometal/can_frame.hpp"
#include "zerometal/capture.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/ecu_main.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal {

/// The first point at which a replayed controller did not do the same as the captured one.
struct ReplayDifference {
  std::uint64_t cycle;                    ///< The first cycle is 1.
  Duration time;                          ///< When the cycle began, since the start.
  std::optional<CapturedFrame> captured;  ///< What was next in the capture, or empty at the end of the cycle.
  std::optional<CanFrame> sent;           ///< What the controller sent instead, or empty if it sent nothing.

  friend bool operator==(const ReplayDifference&, const ReplayDifference&) = default;
};

struct ReplayResult {
  std::uint64_t cycles = 0;  ///< Including the one with the difference.
  std::uint64_t received = 0;
  std::uint64_t sent = 0;  ///< Also counts refused frames.
  std::optional<ReplayDifference> difference;
};

/// Called when the controller enters a state, with the time since the start.
using StateObserver = std::function<void(Duration time, EcuState state)>;

/// Runs a new controller on the captured times and frames, without waiting and without a network. Ends with
/// the capture or at the first difference. The options must be those with which the capture was made.
///
/// The result is the same every time if the controller follows the rules of Controller. Throws CaptureError
/// if the capture is malformed, and what the controller throws.
[[nodiscard]] ReplayResult replay(CaptureReader& capture, const EcuOptions& options,
                                  const ControllerFactory& make_controller, const StateObserver& on_state);

}  // namespace zerometal
