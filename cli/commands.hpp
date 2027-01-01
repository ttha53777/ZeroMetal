#pragma once

#include <iosfwd>
#include <string>

#include "boot_options.hpp"

namespace zerometal::cli {

/// Runs the vehicle until SIGINT, SIGTERM, the duration or the end of every ECU. Returns exit_failure if
/// ECUs are already running on the interface, or if an ECU ended before it was asked to or did not stop
/// cleanly. An injected crash does not count. Available on Linux only.
[[nodiscard]] int boot(const BootOptions& options, std::ostream& err);

/// Listens to the bus briefly, without sending, and prints what was heard. Returns exit_success only if
/// the whole vehicle is operational. Available on Linux only.
[[nodiscard]] int status(const std::string& interface, std::ostream& out);

}  // namespace zerometal::cli
