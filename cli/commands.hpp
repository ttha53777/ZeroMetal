#pragma once

#include <iosfwd>
#include <optional>
#include <string>

#include "zerometal/clock.hpp"

namespace zerometal::cli {

/// Runs the vehicle until SIGINT, SIGTERM, `duration` or the end of every ECU. Returns exit_failure if
/// ECUs are already running on the interface, or if an ECU ended before it was asked to or did not stop
/// cleanly. Available on Linux only.
[[nodiscard]] int boot(const std::string& interface, std::optional<Duration> duration, std::ostream& err);

/// Listens to the bus briefly, without sending, and prints what was heard. Returns exit_success only if
/// the whole vehicle is operational. Available on Linux only.
[[nodiscard]] int status(const std::string& interface, std::ostream& out);

}  // namespace zerometal::cli
