#include "cli.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <ostream>
#include <string>
#include <system_error>

#include "zerometal/version.hpp"

#ifdef __linux__
#include "commands.hpp"
#endif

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
    "  --version            Print the version and exit\n"
    "  --help               Print this message and exit\n";

struct Options {
  std::string interface = "vcan0";
  std::optional<Duration> duration;
};

int usage_error(std::ostream& err, std::string_view problem, std::string_view argument) {
  err << "zerometal: " << problem << argument << '\n' << usage;
  return exit_usage_error;
}

int run_command(std::string_view command, const Options& options, std::ostream& out, std::ostream& err) {
#ifdef __linux__
  return command == "boot" ? boot(options.interface, options.duration, err) : status(options.interface, out);
#else
  static_cast<void>(options);
  static_cast<void>(out);
  err << "zerometal: " << command << " needs SocketCAN, which is available on Linux only\n";
  return exit_failure;
#endif
}

}  // namespace

std::optional<Duration> parse_duration(std::string_view text) noexcept {
  constexpr std::size_t max_digits = 9;  // Keeps the result within the range of Duration.
  const auto digits = std::min(text.find_first_not_of("0123456789"), text.size());
  const auto unit = text.substr(digits);
  if (digits == 0 || digits > max_digits || (unit != "ms" && unit != "s")) {
    return std::nullopt;
  }
  std::int64_t count = 0;
  const auto number = text.substr(0, digits);
  std::from_chars(number.data(), number.data() + number.size(), count);
  if (count == 0) {
    return std::nullopt;
  }
  return unit == "s" ? Duration{std::chrono::seconds{count}} : Duration{std::chrono::milliseconds{count}};
}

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

  Options options;
  for (auto rest = args.subspan(1); !rest.empty(); rest = rest.subspan(2)) {
    const auto option = rest.front();
    if (option != "--interface" && (option != "--duration" || command != "boot")) {
      return usage_error(err, "unknown option: ", option);
    }
    if (rest.size() < 2 || rest[1].empty()) {
      return usage_error(err, "missing value for ", option);
    }
    const auto value = rest[1];
    if (option == "--interface") {
      options.interface = value;
    } else if (options.duration = parse_duration(value); !options.duration) {
      return usage_error(err, "invalid duration: ", value);
    }
  }
  return run_command(command, options, out, err);
}

}  // namespace zerometal::cli
