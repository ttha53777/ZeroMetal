#pragma once

#include <sys/types.h>

#include <cstdint>
#include <optional>
#include <string>
#include <variant>

#include "zerometal/child_process.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/ecu_id.hpp"
#include "zerometal/ecu_report.hpp"
#include "zerometal/fault.hpp"
#include "zerometal/log_time.hpp"
#include "zerometal/protocol.hpp"

namespace zerometal::cli {

struct RunStarted {
  std::string interface;
};

struct EcuStarted {
  std::optional<EcuId> id;
  std::string program;
  pid_t process;
};

struct DeadlinesMissed {
  std::uint64_t count;  ///< Since the previous such event of the ECU.
  std::uint64_t total;  ///< Since the start of the ECU.
};

/// The safety ECU asked the others to enter their safe state.
struct SafeStateRequested {
  SafetyFaultKind cause;
};

/// The driver began to brake.
struct DriverBraked {
  std::uint16_t speed;     ///< In millimetres per second.
  std::uint32_t distance;  ///< In millimetres, since the start.
};

struct VehicleStopped {
  std::uint32_t distance;                         ///< In millimetres, since the start.
  std::optional<std::uint32_t> braking_distance;  ///< Since the driver began to brake, if that was before.
};

/// A check that `boot` was given was evaluated, at the end of the run but before the ECUs are stopped.
struct CheckEvaluated {
  std::string check;
  bool passed;
  std::string detail;
};

/// `boot` did not run for longer than expected, and the ECUs probably did not either.
struct MachineStalled {
  Duration duration;
};

struct RunEnded {
  bool clean;  ///< Whether every ECU ran until it was asked to stop, or was crashed on purpose.
};

/// Something that happened in a run with `boot`. An EcuState was entered, a Fault took effect, an ExitStatus
/// is that of an ECU that ended, and a CycleTiming or ForwardedFrames is the last that it or its gateway
/// reported.
struct Event {
  LogTime time;
  std::string ecu;  ///< The ECU concerned; for SafeStateRequested the one at fault; otherwise empty.
  std::variant<RunStarted, EcuStarted, EcuState, Fault, DeadlinesMissed, SafeStateRequested, ExitStatus,
               CycleTiming, ForwardedFrames, DriverBraked, VehicleStopped, CheckEvaluated, MachineStalled,
               RunEnded>
      content;
};

/// Writes an event as a JSON object on one line, without the line end. See docs/architecture.md.
[[nodiscard]] std::string format_event(const Event& event);

}  // namespace zerometal::cli
