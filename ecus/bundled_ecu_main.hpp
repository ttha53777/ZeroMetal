#pragma once

#include <span>
#include <string>

#include "vehicle.hpp"
#include "zerometal/ecu_main.hpp"

namespace zerometal::ecus {

/// Implements main() for a bundled ECU. Without arguments beyond the interface, it takes its place in the
/// built-in vehicle. `make_controller` is called with the EcuOptions, the SafetyTimeouts and the start.
template <typename Factory>
int bundled_ecu_main(int argc, char** argv, const VehicleEcu& ecu, std::span<const EcuId> monitored,
                     const Factory& make_controller) {
  const EcuOptions defaults{.id = ecu.id,
                            .name = std::string{ecu.name},
                            .monitored = {monitored.begin(), monitored.end()},
                            .startup_timeout = safety_timeouts.startup,
                            .heartbeat_timeout = safety_timeouts.heartbeat};
  return ecu_main(argc, argv, defaults, [&](const EcuOptions& options, TimePoint start) {
    const SafetyTimeouts timeouts{.startup = options.startup_timeout,
                                  .heartbeat = options.heartbeat_timeout,
                                  .max_step = safety_timeouts.max_step};
    return make_controller(options, timeouts, start);
  });
}

}  // namespace zerometal::ecus
