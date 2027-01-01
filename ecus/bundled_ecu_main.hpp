#pragma once

#include <memory>
#include <span>
#include <string>

#include "vehicle.hpp"
#include "zerometal/ecu_main.hpp"

namespace zerometal::ecus {

/// Implements main() for a bundled ECU. Without arguments beyond the interface, it takes its place in the
/// built-in vehicle.
template <typename ControllerType>
int bundled_ecu_main(int argc, char** argv, const VehicleEcu& ecu, std::span<const EcuId> monitored) {
  const EcuOptions defaults{.id = ecu.id,
                            .name = std::string{ecu.name},
                            .monitored = {monitored.begin(), monitored.end()},
                            .startup_timeout = safety_timeouts.startup,
                            .heartbeat_timeout = safety_timeouts.heartbeat};
  return ecu_main(argc, argv, defaults, [](const EcuOptions& options, TimePoint start) {
    const SafetyTimeouts timeouts{.startup = options.startup_timeout,
                                  .heartbeat = options.heartbeat_timeout,
                                  .max_step = safety_timeouts.max_step};
    return std::make_unique<ControllerType>(options.monitored, timeouts, start);
  });
}

}  // namespace zerometal::ecus
