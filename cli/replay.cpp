#include <chrono>
#include <fstream>
#include <ostream>
#include <string>
#include <thread>

#include "cli.hpp"
#include "commands.hpp"
#include "zerometal/capture.hpp"
#include "zerometal/child_process.hpp"

namespace zerometal::cli {

int replay(const ReplayCommand& command, std::ostream& err) {
  constexpr std::chrono::milliseconds poll_interval{1};
  std::string program = command.program;
  try {
    std::ifstream file{command.capture};
    if (!file) {
      throw CaptureError{"cannot be read"};
    }
    const auto recorded = CaptureReader{file}.header().program;
    if (program.empty()) {
      program = recorded;
    }
  } catch (const CaptureError& error) {
    err << "zerometal: " << command.capture << ": " << error.what() << '\n';
    return exit_failure;
  }
  // The controller is part of the program, which writes the result itself.
  ChildProcess process{program, {"--replay", command.capture}};
  auto status = process.poll();
  for (; !status; status = process.poll()) {
    std::this_thread::sleep_for(poll_interval);
  }
  if (status->signaled) {
    err << "zerometal: " << program << " was ended by signal " << status->value << '\n';
    return exit_failure;
  }
  return status->value;
}

}  // namespace zerometal::cli
