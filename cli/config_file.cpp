#include "config_file.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <nlohmann/json.hpp>
#include <set>
#include <system_error>
#include <utility>
#include <vector>

#include "vehicle.hpp"
#include "zerometal/duration.hpp"
#include "zerometal/ecu_main.hpp"

namespace zerometal::cli {
namespace {

using nlohmann::json;

[[noreturn]] void fail(const std::string& where, const std::string& problem) {
  throw ConfigError{where.empty() ? problem : where + ": " + problem};
}

std::string quote(std::string_view text) { return "\"" + std::string{text} + "\""; }

/// Parses JSON, rejecting repeated keys, of which the library would silently keep the last.
json parse_json(std::string_view text) {
  std::vector<std::set<std::string>> open_objects;
  const auto check_keys = [&](int /*depth*/, json::parse_event_t event, const json& parsed) {
    if (event == json::parse_event_t::object_start) {
      open_objects.emplace_back();
    } else if (event == json::parse_event_t::object_end) {
      open_objects.pop_back();
    } else if (event == json::parse_event_t::key) {
      const auto& key = parsed.get_ref<const std::string&>();
      if (!open_objects.back().insert(key).second) {
        fail("", "the key " + quote(key) + " is given twice in one object");
      }
    }
    return true;
  };
  try {
    return json::parse(text, check_keys);
  } catch (const json::exception& error) {
    // Drops the library's own error code, such as "[json.exception.parse_error.101] ".
    const std::string_view message{error.what()};
    const auto code_end = message.find("] ");
    fail("", std::string{code_end == std::string_view::npos ? message : message.substr(code_end + 2)});
  }
}

/// Requires an object with no keys other than `allowed`, so that a misspelled key is not ignored.
void check_object(const json& value, const std::string& where,
                  std::initializer_list<std::string_view> allowed) {
  if (!value.is_object()) {
    fail(where, "must be an object");
  }
  for (const auto& entry : value.items()) {
    if (std::ranges::find(allowed, entry.key()) == allowed.end()) {
      fail(where, "unknown key " + quote(entry.key()));
    }
  }
}

const json& required(const json& object, const std::string& where, const std::string& key) {
  const auto entry = object.find(key);
  if (entry == object.end()) {
    fail(where, "missing key " + quote(key));
  }
  return *entry;
}

const std::string& read_string(const json& value, const std::string& where) {
  if (!value.is_string() || value.get_ref<const std::string&>().empty()) {
    fail(where, "must be a string that is not empty");
  }
  return value.get_ref<const std::string&>();
}

Duration read_duration(const json& value, const std::string& where) {
  const auto duration = parse_duration(read_string(value, where));
  if (!duration) {
    fail(where, R"(must be a time such as "500ms" or "30s")");
  }
  return *duration;
}

const json& read_array(const json& value, const std::string& where) {
  if (!value.is_array()) {
    fail(where, "must be an array");
  }
  return value;
}

/// Names appear in faults, so they cannot contain `:` or `@`.
std::string read_name(const json& value, const std::string& where) {
  constexpr std::size_t max_length = 32;
  constexpr std::string_view allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_";
  const auto& name = read_string(value, where);
  if (name.size() > max_length || name.find_first_not_of(allowed) != std::string::npos) {
    fail(where, "must be at most 32 letters, digits, '-' or '_'");
  }
  return name;
}

EcuId read_id(const json& value, const std::string& where) {
  constexpr std::uint64_t max_id = 255;
  // Negative numbers and fractions are not unsigned.
  if (!value.is_number_unsigned() || value.get<std::uint64_t>() < 1 || value.get<std::uint64_t>() > max_id) {
    fail(where, "must be a whole number from 1 to 255");
  }
  return static_cast<EcuId>(value.get<std::uint64_t>());
}

std::string read_controller(const json& value, const std::string& where) {
  const auto& controller = read_string(value, where);
  if (std::ranges::find(ecus::controllers, controller) == ecus::controllers.end()) {
    fail(where, R"(must be "safety", "braking", "propulsion" or "plant")");
  }
  return controller;
}

std::vector<std::string> read_command(const json& value, const std::string& where) {
  std::vector<std::string> command;
  for (const auto& entry : read_array(value, where)) {
    // Arguments can be empty, and a program cannot be.
    if (!entry.is_string() || (command.empty() && entry.get_ref<const std::string&>().empty())) {
      fail(where + "[" + std::to_string(command.size()) + "]",
           command.empty() ? "must be a string that is not empty" : "must be a string");
    }
    command.push_back(entry.get<std::string>());
  }
  if (command.empty()) {
    fail(where, "must have a program");
  }
  return command;
}

/// Reads how an ECU is known on the bus, and how it is connected to it.
void read_connection(const json& entry, const std::string& where, EcuConfig& ecu) {
  const bool knows_zerometal = entry.contains("controller") || entry.contains("program");
  if (entry.contains("id") || knows_zerometal) {
    ecu.id = read_id(required(entry, where, "id"), where + ".id");
  }
  if (entry.contains("command")) {
    static_cast<void>(required(entry, where, "interface"));
  }
  if (!entry.contains("interface")) {
    if (!ecu.id) {
      fail(where, R"(must have an "id", an "interface" or both)");
    }
    return;
  }
  if (knows_zerometal) {
    fail(where + ".interface", R"(is only possible with "command" and "external")");
  }
  ecu.interface = read_string(entry["interface"], where + ".interface");
}

std::vector<EcuConfig> read_ecus(const json& value) {
  const std::string key = "ecus";
  std::vector<EcuConfig> result;
  for (const auto& entry : read_array(value, key)) {
    const auto where = key + "[" + std::to_string(result.size()) + "]";
    check_object(entry, where, {"name", "id", "controller", "program", "command", "external", "interface"});
    EcuConfig ecu{.name = read_name(required(entry, where, "name"), where + ".name"),
                  .id = {},
                  .controller = {},
                  .program = {}};
    if (entry.count("controller") + entry.count("program") + entry.count("command") +
            entry.count("external") !=
        1) {
      fail(where, R"(must have exactly one of "controller", "program", "command" and "external")");
    }
    read_connection(entry, where, ecu);
    if (entry.contains("controller")) {
      ecu.controller = read_controller(entry["controller"], where + ".controller");
    } else if (entry.contains("program")) {
      ecu.program = read_string(entry["program"], where + ".program");
    } else if (entry.contains("command")) {
      ecu.command = read_command(entry["command"], where + ".command");
    } else if (entry["external"] == true) {
      ecu.external = true;
    } else {
      fail(where + ".external", "must be true");
    }
    if (std::ranges::find(result, ecu.name, &EcuConfig::name) != result.end()) {
      fail(where + ".name", "another ECU is already called " + quote(ecu.name));
    }
    if (ecu.id && std::ranges::find(result, ecu.id, &EcuConfig::id) != result.end()) {
      fail(where + ".id", "another ECU already has this id");
    }
    result.push_back(std::move(ecu));
  }
  // Those without an id neither watch nor are watched.
  const auto with_id = std::ranges::count_if(result, [](const EcuConfig& ecu) { return ecu.id.has_value(); });
  if (result.empty() || (with_id > 0 && (with_id < 2 || std::ranges::count(result, ecus::safety_controller,
                                                                           &EcuConfig::controller) != 1))) {
    fail(
        key,
        R"(must have exactly one ECU with the controller "safety", and at least one other, unless none has an "id")");
  }
  return result;
}

void read_timeouts(const json& value, SafetyTimeouts& timeouts) {
  const std::string key = "timeouts";
  check_object(value, key, {"startup", "heartbeat"});
  if (value.contains("startup")) {
    timeouts.startup = read_duration(value["startup"], key + ".startup");
  }
  if (value.contains("heartbeat")) {
    timeouts.heartbeat = read_duration(value["heartbeat"], key + ".heartbeat");
    if (timeouts.heartbeat <= default_heartbeat_period) {
      fail(key + ".heartbeat",
           "must be longer than the heartbeat period, " + format_duration(default_heartbeat_period));
    }
  }
}

std::vector<EcuFault> read_faults(const json& value, const VehicleConfig& vehicle) {
  const std::string key = "faults";
  std::vector<EcuFault> faults;
  for (const auto& entry : read_array(value, key)) {
    const auto where = key + "[" + std::to_string(faults.size()) + "]";
    const auto& text = read_string(entry, where);
    const auto fault = parse_ecu_fault(text, vehicle);
    if (!fault) {
      fail(where, "invalid fault or unknown ECU: " + quote(text));
    }
    faults.push_back(*fault);
  }
  return faults;
}

std::vector<ScheduledFrame> read_frames(const json& value) {
  const std::string key = "send";
  std::vector<ScheduledFrame> frames;
  for (const auto& entry : read_array(value, key)) {
    const auto where = key + "[" + std::to_string(frames.size()) + "]";
    const auto& text = read_string(entry, where);
    const auto frame = parse_scheduled_frame(text);
    if (!frame) {
      fail(where, "invalid frame or time: " + quote(text));
    }
    frames.push_back(*frame);
  }
  return frames;
}

std::vector<Check> read_checks(const json& value) {
  const std::string key = "checks";
  std::vector<Check> checks;
  for (const auto& entry : read_array(value, key)) {
    const auto where = key + "[" + std::to_string(checks.size()) + "]";
    const auto& text = read_string(entry, where);
    const auto check = parse_check(text);
    if (!check) {
      fail(where, "invalid check: " + quote(text));
    }
    checks.push_back(*check);
  }
  return checks;
}

}  // namespace

BootOptions parse_config(std::string_view text) {
  const json root = parse_json(text);
  check_object(root, "", {"interface", "duration", "timeouts", "ecus", "send", "faults", "checks"});
  BootOptions options;
  if (root.contains("interface")) {
    options.interface = read_string(root["interface"], "interface");
  }
  if (root.contains("duration")) {
    options.duration = read_duration(root["duration"], "duration");
  }
  if (root.contains("timeouts")) {
    read_timeouts(root["timeouts"], options.vehicle.timeouts);
  }
  if (root.contains("ecus")) {
    options.vehicle.ecus = read_ecus(root["ecus"]);
  }
  if (root.contains("faults")) {
    options.faults = read_faults(root["faults"], options.vehicle);
  }
  if (root.contains("send")) {
    options.frames = read_frames(root["send"]);
  }
  if (root.contains("checks")) {
    options.checks = read_checks(root["checks"]);
  }
  return options;
}

BootOptions load_config(const std::string& path) {
  constexpr std::size_t max_size = std::size_t{1024} * 1024;
  std::ifstream file{path, std::ios::binary};
  std::string text(max_size + 1, '\0');
  std::error_code ignored;
  // Some standard libraries read a directory as an empty file.
  if (!file || std::filesystem::is_directory(path, ignored) ||
      file.read(text.data(), static_cast<std::streamsize>(text.size())).bad()) {
    throw ConfigError{path + ": cannot be read"};
  }
  text.resize(static_cast<std::size_t>(file.gcount()));
  if (text.size() > max_size) {
    throw ConfigError{path + ": is larger than 1 MiB"};
  }
  try {
    auto options = parse_config(text);
    for (auto& ecu : options.vehicle.ecus) {
      if (!ecu.program.empty()) {
        // An absolute path replaces the directory.
        ecu.program = (std::filesystem::path{path}.parent_path() / ecu.program).string();
      }
      if (!ecu.command.empty()) {
        ecu.command.front() = (std::filesystem::path{path}.parent_path() / ecu.command.front()).string();
      }
    }
    return options;
  } catch (const ConfigError& error) {
    throw ConfigError{path + ": " + error.what()};
  }
}

}  // namespace zerometal::cli
