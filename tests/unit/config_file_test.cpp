#include "config_file.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;
using namespace zerometal;
using cli::ConfigError;
using cli::EcuConfig;
using cli::EcuFault;
using cli::load_config;
using cli::parse_config;

/// The message of the error, or an empty string if there is none.
std::string error_of(std::string_view text) {
  try {
    static_cast<void>(parse_config(text));
    return "";
  } catch (const ConfigError& error) {
    return error.what();
  }
}

std::string with_ecus(const std::string& ecus) { return R"({"ecus": [)" + ecus + "]}"; }

const std::string safety = R"({"name": "safety", "id": 1, "controller": "safety"})";

TEST(ParseConfig, ReadsEveryKey) {
  const auto options = parse_config(R"({
    "interface": "vcan7",
    "duration": "30s",
    "timeouts": {"startup": "2s", "heartbeat": "100ms"},
    "faults": ["drop:rear_brakes@1s=30%", "crash:monitor-1@2s"],
    "send": ["601#2B17100064000000@500ms", "000#@10ms"],
    "checks": ["safe-state-within=150ms", "stops-within=12.5m"],
    "ecus": [
      {"name": "rear_brakes", "id": 255, "controller": "braking"},
      {"name": "monitor-1", "id": 9, "controller": "safety"}
    ]
  })");

  EXPECT_EQ(options.interface, "vcan7");
  EXPECT_EQ(options.duration, 30s);
  EXPECT_EQ(options.vehicle.timeouts.startup, 2s);
  EXPECT_EQ(options.vehicle.timeouts.heartbeat, 100ms);
  EXPECT_EQ(options.vehicle.timeouts.max_step, cli::built_in_vehicle().timeouts.max_step);
  EXPECT_EQ(
      options.vehicle.ecus,
      (std::vector{EcuConfig{.name = "rear_brakes", .id = EcuId{255}, .controller = "braking", .program = ""},
                   EcuConfig{.name = "monitor-1", .id = EcuId{9}, .controller = "safety", .program = ""}}));
  EXPECT_EQ(options.faults,
            (std::vector{
                EcuFault{.ecu = "rear_brakes", .fault = {.kind = FaultKind::drop, .time = 1s, .percent = 30}},
                EcuFault{.ecu = "monitor-1", .fault = {.kind = FaultKind::crash, .time = 2s}}}));
  EXPECT_EQ(options.frames, (std::vector{*cli::parse_scheduled_frame("601#2B17100064000000@500ms"),
                                         cli::ScheduledFrame{.frame = {}, .time = 10ms}}));
  EXPECT_EQ(options.checks, (std::vector{*cli::parse_check("safe-state-within=150ms"),
                                         *cli::parse_check("stops-within=12.5m")}));
}

TEST(ParseConfig, KeepsDefaultsForWhatIsLeftOut) {
  const auto options = parse_config(R"({"timeouts": {"heartbeat": "21ms"}})");
  const auto built_in = cli::built_in_vehicle();

  EXPECT_EQ(options.interface, "vcan0");
  EXPECT_EQ(options.duration, std::nullopt);
  EXPECT_EQ(options.vehicle.timeouts.startup, built_in.timeouts.startup);
  EXPECT_EQ(options.vehicle.timeouts.heartbeat, 21ms);
  EXPECT_EQ(options.vehicle.ecus, built_in.ecus);
  EXPECT_TRUE(options.faults.empty());
  EXPECT_TRUE(options.frames.empty());
  EXPECT_TRUE(options.checks.empty());
}

TEST(ParseConfig, ExplainsWhatIsWrong) {
  const std::vector<std::pair<std::string, std::string>> cases{
      {"[]", "must be an object"},
      {R"({"ecu": []})", R"(unknown key "ecu")"},
      {R"({"interface": "a", "interface": "b"})", R"(the key "interface" is given twice in one object)"},
      {R"({"interface": ""})", "interface: must be a string that is not empty"},
      {R"({"interface": 0})", "interface: must be a string that is not empty"},
      {R"({"duration": 30})", "duration: must be a string that is not empty"},
      {R"({"duration": "30"})", R"(duration: must be a time such as "500ms" or "30s")"},
      {R"({"timeouts": "60ms"})", "timeouts: must be an object"},
      {R"({"timeouts": {"step": "1s"}})", R"(timeouts: unknown key "step")"},
      {R"({"timeouts": {"startup": "0s"}})", R"(timeouts.startup: must be a time such as "500ms" or "30s")"},
      {R"({"timeouts": {"heartbeat": "20ms"}})",
       "timeouts.heartbeat: must be longer than the heartbeat period, 20ms"},
      {R"({"faults": "crash:braking@1s"})", "faults: must be an array"},
      {R"({"faults": ["mute:braking@1s", "crash:steering@1s"]})",
       R"(faults[1]: invalid fault or unknown ECU: "crash:steering@1s")"},
      {R"({"send": "601#@1s"})", "send: must be an array"},
      {R"({"send": ["601#@1s", "601#"]})", R"(send[1]: invalid frame or time: "601#")"},
      {R"({"checks": "stays-operational"})", "checks: must be an array"},
      {R"({"checks": ["stays-operational", "stops"]})", R"(checks[1]: invalid check: "stops")"},
  };
  for (const auto& [text, message] : cases) {
    EXPECT_EQ(error_of(text), message) << text;
  }
}

TEST(ParseConfig, ExplainsWhatIsWrongWithAnEcu) {
  const std::string one_safety =
      R"(ecus: must have exactly one ECU with the controller "safety", and at least one other, )"
      R"(unless none has an "id")";
  const std::string either =
      R"(ecus[1]: must have exactly one of "controller", "program", "command" and "external")";
  const std::string bad_id = "ecus[1].id: must be a whole number from 1 to 255";
  const std::string bad_name = "ecus[1].name: must be at most 32 letters, digits, '-' or '_'";
  const std::vector<std::pair<std::string, std::string>> cases{
      {"", one_safety},
      {safety, one_safety},
      {R"({"name": "a", "id": 2, "controller": "braking"})", one_safety},
      {safety + R"(, {"name": "a", "id": 2, "controller": "safety"})", one_safety},
      {safety + ", 2", "ecus[1]: must be an object"},
      {safety + R"(, {"name": "a", "id": 2})", either},
      {safety + R"(, {"name": "a", "id": 2, "controller": "braking", "program": "a"})", either},
      {safety + R"(, {"name": "a", "id": 2, "controller": "braking", "external": true})", either},
      {safety + R"(, {"name": "a", "id": 2, "program": "a", "external": false})", either},
      {safety + R"(, {"name": "a", "id": 2, "external": false})", "ecus[1].external: must be true"},
      {safety + R"(, {"name": "a", "id": 2, "external": "true"})", "ecus[1].external: must be true"},
      {R"({"name": "safety", "id": 1, "external": true}, {"name": "a", "id": 2, "controller": "braking"})",
       one_safety},
      {safety + R"(, {"name": "a", "id": 2, "program": ""})",
       "ecus[1].program: must be a string that is not empty"},
      {safety + R"(, {"id": 2, "controller": "braking"})", R"(ecus[1]: missing key "name")"},
      {safety + R"(, {"name": "a", "id": 2, "controller": "braking", "x": 1})",
       R"(ecus[1]: unknown key "x")"},
      {safety + R"(, {"name": "a", "id": 2, "controller": "steering"})",
       R"(ecus[1].controller: must be "safety", "braking", "propulsion" or "plant")"},
      {safety + R"(, {"name": "safety", "id": 2, "controller": "braking"})",
       R"(ecus[1].name: another ECU is already called "safety")"},
      {safety + R"(, {"name": "a", "id": 1, "controller": "braking"})",
       "ecus[1].id: another ECU already has this id"},
      {safety + R"(, {"name": "a", "id": 0, "controller": "braking"})", bad_id},
      {safety + R"(, {"name": "a", "id": 256, "controller": "braking"})", bad_id},
      {safety + R"(, {"name": "a", "id": -1, "controller": "braking"})", bad_id},
      {safety + R"(, {"name": "a", "id": 2.0, "controller": "braking"})", bad_id},
      {safety + R"(, {"name": "a", "id": "2", "controller": "braking"})", bad_id},
      {safety + R"(, {"name": "a:b", "id": 2, "controller": "braking"})", bad_name},
      {safety + R"(, {"name": ")" + std::string(33, 'a') + R"(", "id": 2, "controller": "braking"})",
       bad_name},
  };
  for (const auto& [ecus, message] : cases) {
    EXPECT_EQ(error_of(with_ecus(ecus)), message) << ecus;
  }
}

TEST(ParseConfig, ReadsExternalEcus) {
  const auto options = parse_config(with_ecus(safety + R"(, {"name": "brakes", "id": 2, "external": true})"));

  ASSERT_EQ(options.vehicle.ecus.size(), 2);
  EXPECT_FALSE(options.vehicle.ecus[0].external);
  EXPECT_EQ(options.vehicle.ecus[1],
            (EcuConfig{.name = "brakes", .id = EcuId{2}, .controller = "", .program = "", .external = true}));
}

TEST(ParseConfig, ReadsCommandsWithTheirInterfaces) {
  const auto ecus =
      parse_config(with_ecus(R"({"name": "a", "interface": "vcan1", "command": ["/bin/a", "-i", ""]},
                                              {"name": "b", "interface": "can0", "external": true})"))
          .vehicle.ecus;

  ASSERT_EQ(ecus.size(), 2);
  EXPECT_EQ(ecus[0], (EcuConfig{.name = "a",
                                .id = {},
                                .controller = "",
                                .program = "",
                                .command = {"/bin/a", "-i", ""},
                                .interface = "vcan1"}));
  EXPECT_EQ(
      ecus[1],
      (EcuConfig{
          .name = "b", .id = {}, .controller = "", .program = "", .external = true, .interface = "can0"}));
}

TEST(ParseConfig, WatchesOnlyEcusWithAnId) {
  const std::string command = R"({"name": "c", "interface": "vcan1", "command": ["c"])";
  EXPECT_EQ(error_of(with_ecus(command + "}")), "");
  EXPECT_EQ(
      error_of(with_ecus(safety + R"(, {"name": "a", "id": 2, "controller": "braking"}, )" + command + "}")),
      "");
  EXPECT_EQ(error_of(with_ecus(safety + ", " + command + R"(, "id": 2})")), "");
  // The safety ECU would have nobody to watch, and this one nobody to watch it.
  EXPECT_NE(error_of(with_ecus(safety + ", " + command + "}")), "");
  EXPECT_NE(error_of(with_ecus(command + R"(, "id": 2})")), "");
}

TEST(ParseConfig, ExplainsWhatIsWrongWithACommand) {
  const std::vector<std::pair<std::string, std::string>> cases{
      {R"({"name": "a", "command": ["a"]})", R"(ecus[0]: missing key "interface")"},
      {R"({"name": "a", "interface": "vcan1", "command": []})", "ecus[0].command: must have a program"},
      {R"({"name": "a", "interface": "vcan1", "command": "a"})", "ecus[0].command: must be an array"},
      {R"({"name": "a", "interface": "vcan1", "command": [""]})",
       "ecus[0].command[0]: must be a string that is not empty"},
      {R"({"name": "a", "interface": "vcan1", "command": ["a", 1]})", "ecus[0].command[1]: must be a string"},
      {R"({"name": "a", "interface": "", "command": ["a"]})",
       "ecus[0].interface: must be a string that is not empty"},
      {R"({"name": "a", "external": true})", R"(ecus[0]: must have an "id", an "interface" or both)"},
      {R"({"name": "a", "program": "a"})", R"(ecus[0]: missing key "id")"},
      {R"({"name": "a", "id": 1, "interface": "vcan1", "controller": "safety"})",
       R"(ecus[0].interface: is only possible with "command" and "external")"},
  };
  for (const auto& [ecus, message] : cases) {
    EXPECT_EQ(error_of(with_ecus(ecus)), message) << ecus;
  }
}

TEST(ParseConfig, LocatesSyntaxErrors) {
  for (const std::string_view text : {"", "{", R"({"interface": "a",})", "{} {}", "{/* */}", "\xff"}) {
    EXPECT_TRUE(error_of(text).starts_with("parse error at line 1, column ")) << text << error_of(text);
  }
  EXPECT_TRUE(error_of("{\n\"interface\" 1}").starts_with("parse error at line 2, column "));
}

TEST(ParseConfig, AcceptsTheSameKeyInDifferentObjects) {
  EXPECT_EQ(error_of(with_ecus(safety + R"(, {"name": "a", "id": 2, "controller": "braking"})")), "");
}

TEST(LoadConfig, NamesTheFileInErrors) {
  const auto message_of = [](const std::string& path) -> std::string {
    try {
      static_cast<void>(load_config(path));
      return "";
    } catch (const ConfigError& error) {
      return error.what();
    }
  };
  const auto directory = std::filesystem::path{::testing::TempDir()} / "zerometal_config_file_test";
  std::filesystem::create_directories(directory);
  const auto large = (directory / "large.json").string();
  std::ofstream{large} << std::string(std::size_t{1024} * 1024 + 1, ' ');
  const auto invalid = (directory / "invalid.json").string();
  std::ofstream{invalid} << "[]";

  EXPECT_EQ(message_of((directory / "missing.json").string()),
            (directory / "missing.json").string() + ": cannot be read");
  EXPECT_EQ(message_of(directory.string()), directory.string() + ": cannot be read");
  EXPECT_EQ(message_of(large), large + ": is larger than 1 MiB");
  EXPECT_EQ(message_of(invalid), invalid + ": must be an object");

  std::filesystem::remove_all(directory);
}

TEST(LoadConfig, FindsProgramsRelativeToTheFile) {
  const auto path = std::filesystem::path{::testing::TempDir()} / "zerometal_programs_test.json";
  std::ofstream{path} << with_ecus(safety + R"(, {"name": "a", "id": 2, "program": "build/a"},
                                                 {"name": "b", "id": 3, "program": "/opt/b"},
                                                 {"name": "c", "interface": "vcan1", "command": ["bin/c", "bin/d"]})");
  const auto ecus = load_config(path.string()).vehicle.ecus;
  std::filesystem::remove(path);

  ASSERT_EQ(ecus.size(), 4U);
  EXPECT_EQ(ecus[0].program, "");
  EXPECT_EQ(ecus[1].controller, "");
  EXPECT_EQ(ecus[1].program, (std::filesystem::path{::testing::TempDir()} / "build/a").string());
  EXPECT_EQ(ecus[2].program, "/opt/b");
  EXPECT_EQ(ecus[3].command, (std::vector<std::string>{
                                 (std::filesystem::path{::testing::TempDir()} / "bin/c").string(), "bin/d"}));
}

TEST(ExampleConfigs, AreValid) {
  static_cast<void>(load_config(ZEROMETAL_CONFIGS "/../examples/custom-controller/vehicle.json"));
  for (const std::string directory : {ZEROMETAL_CONFIGS, ZEROMETAL_CONFIGS "/../examples/canopen"}) {
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::directory_iterator{directory}) {
      if (entry.path().extension() == ".json") {
        EXPECT_EQ(find_conflict(load_config(entry.path().string())), std::nullopt) << entry.path();
        ++count;
      }
    }
    EXPECT_GT(count, 0U) << directory;
  }
}

TEST(ExampleConfigs, DefaultDescribesTheBuiltInVehicle) {
  const auto options = load_config(ZEROMETAL_CONFIGS "/default.json");
  const cli::BootOptions defaults;

  EXPECT_EQ(options.interface, defaults.interface);
  EXPECT_EQ(options.duration, defaults.duration);
  EXPECT_EQ(options.vehicle.ecus, defaults.vehicle.ecus);
  EXPECT_EQ(options.vehicle.timeouts.startup, defaults.vehicle.timeouts.startup);
  EXPECT_EQ(options.vehicle.timeouts.heartbeat, defaults.vehicle.timeouts.heartbeat);
}

}  // namespace
