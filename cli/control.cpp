#include <ostream>
#include <stdexcept>

#include "cli.hpp"
#include "commands.hpp"
#include "control_socket.hpp"

namespace zerometal::cli {

int control(const ControlCommand& command, std::ostream& out, std::ostream& err) {
  try {
    out << send_control_request(command.interface, command.request);
    return exit_success;
  } catch (const std::runtime_error& error) {
    err << "zerometal: " << error.what() << '\n';
    return exit_failure;
  }
}

}  // namespace zerometal::cli
