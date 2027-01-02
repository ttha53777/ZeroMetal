#include "cli.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <ostream>
#include <string>

#include "boot_options.hpp"
#include "commands.hpp"
#include "config_file.hpp"
#include "trace.hpp"
#include "zerometal/duration.hpp"
#include "zerometal/version.hpp"

namespace zerometal::cli {
namespace {

constexpr std::string_view usage =
    "Usage: zerometal boot [<file>] [options]\n"
    "       zerometal status [<file>] [--interface <name>]\n"
    "       zerometal trace [<file>] [--interface <name>] [--duration <time>]\n"
    "       zerometal trace [<file>] --from <recording>\n"
    "       zerometal replay <capture> [--program <path>]\n"
    "       zerometal inspect <ecu> [--interface <name>]\n"
    "       zerometal fault <ecu> <fault> [--interface <name>]\n"
    "       zerometal shutdown [--interface <name>]\n"
    "\n"
    "Commands, for Linux except where noted:\n"
    "  boot        Run the ECUs of a vehicle until Ctrl-C\n"
    "  status      Listen to the bus briefly and print the state of each ECU\n"
    "  trace       Print every frame on the bus, or in a recording (on any system), with its meaning\n"
    "  replay      Run one ECU again on what it received in an earlier run, and compare what it sends\n"
    "  inspect     Print the process, missed deadlines, cycle times and faults of an ECU\n"
    "  fault       Inject a fault at once, such as crash or drop=30%\n"
    "  shutdown    Stop the vehicle and wait until it has stopped\n"
    "The last three act on a vehicle that you are running with boot on the same interface.\n"
    "\n"
    "The JSON file describes the vehicle and, for boot, the run; see docs/configuration.md. Without\n"
    "one, the vehicle has a safety, a braking and a propulsion ECU. Options take precedence over the\n"
    "file, except that faults, frames and checks are added to those in the file.\n"
    "\n"
    "Options:\n"
    "  --interface <name>   CAN interface to use (default: vcan0)\n"
    "  --duration <time>    boot and trace: stop after this long, such as 500ms or 30s\n"
    "  --record <file>      boot only: write every frame to a new file, in the format of candump -l\n"
    "  --events <file>      boot only: write faults, state changes, missed deadlines, cycle times and the\n"
    "                       start and end of each ECU to a new file, as one JSON object per line\n"
    "  --capture <dir>      boot only: write all that each ECU receives and sends to a file in a new\n"
    "                       directory, for replay\n"
    "  --program <path>     replay only: run this instead of the program that made the capture\n"
    "  --from <recording>   trace only: read such a file instead of the bus\n"
    "  --fault <fault>      boot only, repeatable: inject a fault at a time after the start:\n"
    "                         crash:<ecu>@<time>              kill the ECU process\n"
    "                         mute:<ecu>@<time>               discard every frame it sends\n"
    "                         freeze:<ecu>@<time>             repeat old data in all but its heartbeats\n"
    "                         drop:<ecu>@<time>=<percent>%     discard some of the frames\n"
    "                         malform:<ecu>@<time>=<percent>%  cut the last byte off some frames\n"
    "                         delay:<ecu>@<time>=<time>        send every frame this much later\n"
    "                         overrun:<ecu>@<time>=<time>      make every control cycle longer\n"
    "  --send <frame>       boot only, repeatable: put a frame on the bus at a time after the start, such "
    "as\n"
    "                       601#2B17100064000000@500ms\n"
    "  --check <check>      boot only, repeatable: exit with status 1, or 3 if inconclusive, unless\n"
    "                       this is true of the run:\n"
    "                         safe-state-within=<time>  every ECU entered its safe state after a fault\n"
    "                         stops-within=<distance>   the vehicle stopped, such as 15m after braking\n"
    "                         stays-operational         no ECU entered its safe state or ended\n"
    "                         frame-within=<pattern>@<time>  a frame appeared after a fault, such as\n"
    "                                                   081#3081@400ms, and none like it before\n"
    "                         no-frame=<pattern>        no such frame appeared\n"
    "  --version            Print the version and exit\n"
    "  --help               Print this message and exit\n";

int usage_error(std::ostream& err, std::string_view problem, std::string_view argument) {
  err << "zerometal: " << problem << argument << '\n' << usage;
  return exit_usage_error;
}

/// Replaces `options` with those in a file, or explains what is wrong with it and returns false.
bool load_file(std::string_view path, BootOptions& options, std::ostream& err) {
  try {
    options = load_config(std::string{path});
    return true;
  } catch (const ConfigError& error) {
    err << "zerometal: " << error.what() << '\n';
    return false;
  }
}

/// Applies an option of `boot`, `status` or `trace`. Returns false if the value is invalid.
bool apply_option(std::string_view option, std::string_view value, BootOptions& options) {
  if (option == "--interface") {
    options.interface = value;
    return true;
  }
  if (option == "--record" || option == "--from") {
    options.recording = value;
    return true;
  }
  if (option == "--events") {
    options.events = value;
    return true;
  }
  if (option == "--capture") {
    options.captures = value;
    return true;
  }
  if (option == "--duration") {
    options.duration = parse_duration(value);
    return options.duration.has_value();
  }
  if (option == "--send") {
    const auto frame = parse_scheduled_frame(value);
    if (frame) {
      options.frames.push_back(*frame);
    }
    return frame.has_value();
  }
  if (option == "--check") {
    const auto check = parse_check(value);
    if (check) {
      options.checks.push_back(*check);
    }
    return check.has_value();
  }
  const auto fault = parse_ecu_fault(value, options.vehicle);
  if (fault) {
    options.faults.push_back(*fault);
  }
  return fault.has_value();
}

int run_command(std::string_view command, const BootOptions& options, std::ostream& out, std::ostream& err) {
  if (command == "trace" && !options.recording.empty()) {
    return trace_recording(options, out, err);
  }
#ifdef __linux__
  if (command == "trace") {
    return trace_bus(options, out, err);
  }
  return command == "boot" ? boot(options, err) : status(options, out);
#else
  static_cast<void>(options);
  static_cast<void>(out);
  err << "zerometal: " << command << " needs SocketCAN, which is available on Linux only\n";
  return exit_failure;
#endif
}

/// For `boot`, `status` and `trace`.
bool is_option_of(std::string_view command, std::string_view option) {
  if (option == "--duration") {
    return command != "status";
  }
  if (option == "--fault" || option == "--send" || option == "--check" || option == "--record" ||
      option == "--events" || option == "--capture") {
    return command == "boot";
  }
  return option == "--interface" || (option == "--from" && command == "trace");
}

/// Reads the file and options of `boot`, `status` or `trace`. Returns the exit status if they are not valid.
std::optional<int> parse_options(std::span<const std::string_view> args, BootOptions& options,
                                 std::ostream& err) {
  const auto command = args.front();
  auto rest = args.subspan(1);
  if (!rest.empty() && !rest.front().starts_with('-')) {
    if (!load_file(rest.front(), options, err)) {
      return exit_usage_error;
    }
    rest = rest.subspan(1);
  }
  if (command == "trace") {
    // The file describes a run with `boot`. A trace only needs to know the vehicle and where to find it.
    options.duration.reset();
    options.faults.clear();
    options.frames.clear();
    options.checks.clear();
    for (auto& ecu : options.vehicle.ecus) {
      ecu.interface.clear();  // So that --interface can name it, to see what the ECU itself sends.
    }
  }
  for (const auto given = rest; !rest.empty(); rest = rest.subspan(2)) {
    const auto option = rest.front();
    if (!is_option_of(command, option)) {
      return usage_error(err, "unknown option: ", option);
    }
    if (rest.size() < 2 || rest[1].empty()) {
      return usage_error(err, "missing value for ", option);
    }
    if (option == "--from" && given.size() > 2) {
      return usage_error(err, "cannot be combined with other options: ", option);
    }
    const auto value = rest[1];
    if (!apply_option(option, value, options)) {
      // Such as "invalid fault: ", from "--fault".
      return usage_error(err, std::string{"invalid "}.append(option.substr(2)).append(": "), value);
    }
  }
  if (const auto conflict = find_conflict(options)) {
    return usage_error(err, "cannot run: ", *conflict);
  }
  return std::nullopt;
}

int run_replay(std::span<const std::string_view> args, std::ostream& err) {
  const auto command = args.front();
  const auto rest = args.subspan(1);
  if (rest.empty() || rest.front().empty() || rest.front().starts_with('-')) {
    return usage_error(err, "missing capture for ", command);
  }
  std::string program;
  for (auto options = rest.subspan(1); !options.empty(); options = options.subspan(2)) {
    if (options.front() != "--program") {
      return usage_error(err, "unknown option: ", options.front());
    }
    if (options.size() < 2 || options[1].empty()) {
      return usage_error(err, "missing value for ", options.front());
    }
    program = options[1];
  }
#ifdef __linux__
  return replay({.capture = std::string{rest.front()}, .program = program}, err);
#else
  err << "zerometal: " << command << " is available on Linux only\n";
  return exit_failure;
#endif
}

/// The number of arguments after `inspect`, `fault` or `shutdown`, or nullopt for any other command.
std::optional<std::size_t> control_argument_count(std::string_view command) {
  if (command == "shutdown") {
    return 0;
  }
  if (command == "inspect") {
    return 1;
  }
  return command == "fault" ? std::optional<std::size_t>{2} : std::nullopt;
}

int run_control_command(std::span<const std::string_view> args, std::size_t count, std::ostream& out,
                        std::ostream& err) {
  const auto command = args.front();
  const auto given = static_cast<std::size_t>(
      std::ranges::find_if(args.subspan(1), [](std::string_view arg) { return arg.starts_with('-'); }) -
      args.subspan(1).begin());
  if (given != count) {
    return usage_error(err, "wrong number of arguments for ", command);
  }
  if (command == "fault" && !parse_fault_without_time(args[2])) {
    return usage_error(err, "invalid fault: ", args[2]);
  }
  std::string interface = BootOptions{}.interface;
  for (auto rest = args.subspan(1 + count); !rest.empty(); rest = rest.subspan(2)) {
    if (rest.front() != "--interface") {
      return usage_error(err, "unknown option: ", rest.front());
    }
    if (rest.size() < 2 || rest[1].empty()) {
      return usage_error(err, "missing value for ", rest.front());
    }
    interface = rest[1];
  }
  std::string request{command};
  for (const auto argument : args.subspan(1, count)) {
    request.append(" ").append(argument);
  }
#ifdef __linux__
  return control({.interface = interface, .request = request}, out, err);
#else
  static_cast<void>(out);
  err << "zerometal: " << command << " is available on Linux only\n";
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
  if (const auto count = control_argument_count(command)) {
    return run_control_command(args, *count, out, err);
  }
  if (command == "replay") {
    return run_replay(args, err);
  }
  if (command != "boot" && command != "status" && command != "trace") {
    return usage_error(err, "unknown command: ", command);
  }
  BootOptions options;
  if (const auto error = parse_options(args, options, err)) {
    return *error;
  }
  return run_command(command, options, out, err);
}

}  // namespace zerometal::cli
