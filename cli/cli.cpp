#include "cli.hpp"

#include <algorithm>
#include <optional>
#include <ostream>
#include <string>

#include "boot_options.hpp"
#include "commands.hpp"
#include "zerometal/duration.hpp"
#include "zerometal/version.hpp"

namespace zerometal::cli {
namespace {

constexpr std::string_view usage =
    "Usage: zerometal <command> [options]\n"
    "\n"
    "Commands (Linux only):\n"
    "  boot        Run the braking, propulsion and safety ECUs until Ctrl-C\n"
    "  status      Listen to the bus briefly and print the state of each ECU\n"
    "\n"
    "Options:\n"
    "  --interface <name>   CAN interface to use (default: vcan0)\n"
    "  --duration <time>    boot only: stop after this long, such as 500ms or 30s\n"
    "  --fault <fault>      boot only, repeatable: inject a fault at a time after the start:\n"
    "                         crash:<ecu>@<time>              kill the ECU process\n"
    "                         mute:<ecu>@<time>               discard every frame it sends\n"
    "                         drop:<ecu>@<time>=<percent>%     discard some of the frames\n"
    "                         malform:<ecu>@<time>=<percent>%  cut the last byte off some frames\n"
    "                         delay:<ecu>@<time>=<time>        send every frame this much later\n"
    "  --version            Print the version and exit\n"
    "  --help               Print this message and exit\n";

int usage_error(std::ostream& err, std::string_view problem, std::string_view argument) {
  err << "zerometal: " << problem << argument << '\n' << usage;
  return exit_usage_error;
}

int run_command(std::string_view command, const BootOptions& options, std::ostream& out, std::ostream& err) {
#ifdef __linux__
  return command == "boot" ? boot(options, err) : status(options.interface, out);
#else
  static_cast<void>(options);
  static_cast<void>(out);
  err << "zerometal: " << command << " needs SocketCAN, which is available on Linux only\n";
  return exit_failure;
#endif
}

}  // namespace

int run(std::span<const std::string_view> args, std::ostream& out, std::ostream& err) {
  if (args.empty()) {
    err << usage;
    return exit_usage_error;
  }
  if (std::ranges::find(args, "--help") != args.end()) {
    out << usage;
    return exit_success;
  }
  const auto command = args.front();
  if (command == "--version" && args.size() == 1) {
    out << "zerometal " << version() << '\n';
    return exit_success;
  }
  if (command != "boot" && command != "status") {
    return usage_error(err, "unknown command: ", command);
  }

  BootOptions options{.interface = "vcan0", .duration = std::nullopt, .faults = {}};
  for (auto rest = args.subspan(1); !rest.empty(); rest = rest.subspan(2)) {
    const auto option = rest.front();
    if (option != "--interface" && (command != "boot" || (option != "--duration" && option != "--fault"))) {
      return usage_error(err, "unknown option: ", option);
    }
    if (rest.size() < 2 || rest[1].empty()) {
      return usage_error(err, "missing value for ", option);
    }
    const auto value = rest[1];
    if (option == "--interface") {
      options.interface = value;
    } else if (option == "--fault") {
      const auto fault = parse_ecu_fault(value);
      if (!fault) {
        return usage_error(err, "invalid fault: ", value);
      }
      options.faults.push_back(*fault);
    } else if (options.duration = parse_duration(value); !options.duration) {
      return usage_error(err, "invalid duration: ", value);
    }
  }
  if (const auto conflict = find_conflict(options)) {
    return usage_error(err, "invalid faults: ", *conflict);
  }
  return run_command(command, options, out, err);
}

}  // namespace zerometal::cli
