#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "zerometal/clock.hpp"
#include "zerometal/controller.hpp"
#include "zerometal/ecu_id.hpp"

namespace zerometal {

struct EcuOptions {
  EcuId id;
  std::string name;
  Duration control_period = std::chrono::milliseconds{10};
  std::uint32_t cycles_per_heartbeat = 2;
};

/// Creates the controller, given the time at which the ECU starts.
using ControllerFactory = std::function<std::unique_ptr<Controller>(TimePoint start)>;

/// Implements main() for an ECU process on a SocketCAN interface. Available on Linux only.
///
/// Arguments: `<can-interface> [--fault <fault>]...`, where a fault is in the form accepted by
/// parse_fault(), except a crash. It applies to outgoing frames without the controller noticing. Runs until
/// SIGTERM or SIGINT, which take effect after the current cycle. Returns the exit status: 0 after a signal, 1
/// on a runtime error, 2 on wrong usage. Timing is best effort; missed deadlines are counted and reported on
/// exit.
[[nodiscard]] int ecu_main(int argc, char** argv, const EcuOptions& options,
                           const ControllerFactory& make_controller);

}  // namespace zerometal
