#pragma once

#include <iosfwd>
#include <string>

#include "boot_options.hpp"

namespace zerometal::cli {

/// Runs the vehicle until SIGINT, SIGTERM, the duration or the end of every ECU. Returns exit_failure if
/// ECUs are already running on the interface, or if an ECU ended before it was asked to or did not stop
/// cleanly, or if a requested recording failed. An injected crash does not count. Available on Linux only.
[[nodiscard]] int boot(const BootOptions& options, std::ostream& err);

/// A request to the `boot` that runs on an interface, in the form that it understands: `inspect <ecu>`,
/// `fault <ecu> <fault without time>` or `shutdown`.
struct ControlCommand {
  std::string interface;
  std::string request;
};

/// Sends the request and prints the result. A shutdown returns when every ECU has stopped. Returns
/// exit_failure if the request fails. Available on Linux only.
[[nodiscard]] int control(const ControlCommand& command, std::ostream& out, std::ostream& err);

/// Listens to the bus briefly, without sending, and prints what was heard. Returns exit_success only if
/// the whole vehicle is operational. Uses only the interface and the vehicle of the options. Available on
/// Linux only.
[[nodiscard]] int status(const BootOptions& options, std::ostream& out);

}  // namespace zerometal::cli
