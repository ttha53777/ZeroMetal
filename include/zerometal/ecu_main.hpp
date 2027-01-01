#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "zerometal/clock.hpp"
#include "zerometal/controller.hpp"
#include "zerometal/ecu_id.hpp"

namespace zerometal {

inline constexpr Duration default_control_period = std::chrono::milliseconds{10};
inline constexpr std::uint32_t default_cycles_per_heartbeat = 2;
inline constexpr Duration default_heartbeat_period = default_control_period * default_cycles_per_heartbeat;

/// The identity of an ECU and what its controller needs to know about its peers.
struct EcuOptions {
  EcuId id;
  std::string name;
  std::vector<EcuId> monitored;  ///< The ECUs whose heartbeats the controller watches.
  Duration startup_timeout;      ///< Time allowed from start until every monitored ECU is heard.
  Duration heartbeat_timeout;    ///< Silence after which a monitored ECU counts as lost.
  Duration control_period = default_control_period;
  std::uint32_t cycles_per_heartbeat = default_cycles_per_heartbeat;
};

/// Creates the controller, given the options in effect and the time at which the ECU starts.
using ControllerFactory =
    std::function<std::unique_ptr<Controller>(const EcuOptions& options, TimePoint start)>;

/// Implements main() for an ECU process on a SocketCAN interface. Available on Linux only.
///
/// Arguments: `<can-interface> [<option> <value>]...`. `--id <1-255>`, `--name <name>`,
/// `--startup-timeout <duration>` and `--heartbeat-timeout <duration>` replace a value in `defaults`.
/// `--monitor <1-255>` can be repeated, and together these replace the monitored ECUs. `--fault <fault>` can
/// be repeated and takes the form accepted by parse_fault(), except a crash; the controller is not told.
/// `--control-fd <fd>` names a socket for messages, see message_socket.hpp: `fault <fault>` injects a fault
/// at once. The ECU sends an EcuReport when it enters a state, when a fault takes effect, soon after it has
/// missed deadlines, and about twice a second with these and the timing of its cycles.
/// `--capture <file>` writes a capture to a new file, see capture.hpp. Runs until SIGTERM or
/// SIGINT, which take effect after the current cycle. Returns the exit status: 0 after a signal, 1 on a
/// runtime error, 2 on wrong usage. Timing is best effort; missed deadlines are counted and reported on exit.
///
/// With `--replay <file>` as the only arguments, replays a capture instead, see replay.hpp, and needs no
/// interface. Returns 0 if the controller did the same as in the capture, and otherwise 1.
[[nodiscard]] int ecu_main(int argc, char** argv, const EcuOptions& defaults,
                           const ControllerFactory& make_controller);

}  // namespace zerometal
