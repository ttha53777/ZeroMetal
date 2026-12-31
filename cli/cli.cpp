#include "cli.hpp"

#include <ostream>

#include "zerometal/version.hpp"

namespace zerometal::cli {
namespace {

constexpr std::string_view usage =
    "Usage: zerometal <option>\n"
    "\n"
    "Options:\n"
    "  --version   Print the version and exit\n"
    "  --help      Print this message and exit\n";

}  // namespace

int run(std::span<const std::string_view> args, std::ostream& out, std::ostream& err) {
  if (args.size() == 1 && args.front() == "--version") {
    out << "zerometal " << version() << '\n';
    return exit_success;
  }
  if (args.size() == 1 && args.front() == "--help") {
    out << usage;
    return exit_success;
  }
  if (!args.empty()) {
    err << "zerometal: unrecognized arguments:";
    for (const auto arg : args) {
      err << ' ' << arg;
    }
    err << '\n';
  }
  err << usage;
  return exit_usage_error;
}

}  // namespace zerometal::cli
