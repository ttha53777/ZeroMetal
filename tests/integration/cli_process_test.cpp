// Runs the zerometal executable on the interface named by ZEROMETAL_TEST_CAN_INTERFACE.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include "can_bus_test.hpp"
#include "cli.hpp"
#include "zerometal/can_log.hpp"
#include "zerometal/child_process.hpp"
#include "zerometal/log_time.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

constexpr ExitStatus success{.signaled = false, .value = cli::exit_success};
constexpr ExitStatus failure{.signaled = false, .value = cli::exit_failure};

class CliProcessTest : public zerometal::testing::CanBusTest {
 protected:
  struct Result {
    int status;
    std::string out;
    std::string err;
  };

  /// Runs a command on the interface under test, within this process.
  [[nodiscard]] Result control(std::vector<std::string_view> args) const {
    args.insert(args.end(), {"--interface", interface()});
    std::ostringstream out;
    std::ostringstream err;
    const int status = cli::run(args, out, err);
    return {.status = status, .out = out.str(), .err = err.str()};
  }

  /// Runs `zerometal status` within this process.
  [[nodiscard]] int status(std::string& output) const {
    const std::vector<std::string_view> args{"status", "--interface", interface()};
    std::ostringstream out;
    std::ostringstream err;
    const int result = cli::run(args, out, err);
    output = out.str();
    return result;
  }
};

TEST_F(CliProcessTest, BootRunsVehicleUntilInterrupted) {
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", interface()}};
  ASSERT_TRUE(observe_all_operational());

  std::string output;
  EXPECT_EQ(status(output), cli::exit_success) << output;

  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);

  // No ECU is left on the bus.
  EXPECT_EQ(status(output), cli::exit_failure);
  EXPECT_EQ(output,
            "ECU         STATE        LAST HEARTBEAT\n"
            "safety      unknown      none heard\n"
            "braking     unknown      none heard\n"
            "propulsion  unknown      none heard\n");
}

TEST_F(CliProcessTest, BootRefusesBusWithRunningEcus) {
  ChildProcess first{ZEROMETAL_CLI, {"boot", "--interface", interface()}};
  ASSERT_TRUE(observe_all_operational());

  ChildProcess second{ZEROMETAL_CLI, {"boot", "--interface", interface(), "--duration", "1s"}};
  EXPECT_EQ(wait_for_exit(second), failure);

  first.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(first), success);
}

TEST_F(CliProcessTest, BootStopsAfterDuration) {
  const auto start = std::chrono::steady_clock::now();
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", interface(), "--duration", "300ms"}};

  EXPECT_EQ(wait_for_exit(boot), success);
  EXPECT_GE(std::chrono::steady_clock::now() - start, 300ms);
}

TEST_F(CliProcessTest, LostEcuIsVisibleInStatusAndExitStatus) {
  // On SIGUSR1 the shell kills the braking ECU started by this boot, and no other. A trap interrupts
  // `wait`, so it is repeated until boot has ended.
  const std::string script =
      "\"$0\" boot --interface \"$1\" & boot=$!; "
      "trap 'pkill -KILL -P $boot -f zerometal-braking' USR1; trap 'kill $boot' TERM; "
      "while kill -0 $boot 2>/dev/null; do wait $boot; status=$?; done; exit $status";
  ChildProcess shell{"/bin/sh", {"-c", script, ZEROMETAL_CLI, interface()}};
  ASSERT_TRUE(observe_all_operational());
  shell.signal(SIGUSR1);
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId::propulsion, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}));

  std::string output;
  EXPECT_EQ(status(output), cli::exit_failure);
  EXPECT_NE(output.find("braking     unknown      none heard\n"), std::string::npos) << output;
  EXPECT_NE(output.find("Safe state requested: braking heartbeat timeout\n"), std::string::npos) << output;

  shell.signal(SIGTERM);
  EXPECT_EQ(wait_for_exit(shell), failure);
}

TEST_F(CliProcessTest, ShutdownStopsTheVehicleBeforeItReturns) {
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", interface()}};
  ASSERT_TRUE(observe_all_operational());

  EXPECT_EQ(control({"shutdown"}).status, cli::exit_success);
  std::string output;
  EXPECT_EQ(status(output), cli::exit_failure);
  EXPECT_NE(output.find("braking     unknown      none heard\n"), std::string::npos) << output;
  EXPECT_EQ(wait_for_exit(boot), success);

  const auto again = control({"shutdown"});
  EXPECT_EQ(again.status, cli::exit_failure);
  EXPECT_EQ(again.err, "zerometal: you are not running a vehicle on " + interface() + "\n");
}

TEST_F(CliProcessTest, InjectsFaultsIntoARunningVehicle) {
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", interface()}};
  ASSERT_TRUE(observe_all_operational());
  EXPECT_EQ(control({"fault", "steering", "mute"}).err, "zerometal: no ECU is called steering\n");
  ASSERT_EQ(request(), std::nullopt);

  EXPECT_EQ(control({"fault", "braking", "drop=100%"}).status, cli::exit_success);
  EXPECT_TRUE(observe_until([&] { return in_state(EcuId::propulsion, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}));

  const auto braking = control({"inspect", "braking"});
  EXPECT_NE(braking.out.find("Process:           running, "), std::string::npos) << braking.out;
  EXPECT_NE(braking.out.find("Faults:            drop@"), std::string::npos) << braking.out;
  EXPECT_NE(control({"inspect", "safety"}).out.find("Faults:            none\n"), std::string::npos);

  // An injected crash does not count as a failure of boot.
  EXPECT_EQ(control({"fault", "braking", "crash"}).status, cli::exit_success);
  EXPECT_TRUE(observe_until([&] {
    return control({"inspect", "braking"}).out.find("Process:           ended by signal 9\n") !=
           std::string::npos;
  }));
  EXPECT_EQ(control({"fault", "braking", "mute"}).err, "zerometal: braking is not running\n");
  EXPECT_EQ(control({"shutdown"}).status, cli::exit_success);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(CliProcessTest, InspectShowsDeadlinesThatNobodyElseNotices) {
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", interface()}};
  ASSERT_TRUE(observe_all_operational());
  ASSERT_EQ(control({"fault", "braking", "overrun=12ms"}).status, cli::exit_success);

  const auto missed_deadlines = [&] {
    const std::string label = "Missed deadlines:  ";
    const auto text = control({"inspect", "braking"}).out;
    const auto position = text.find(label);
    int missed = -1;  // Stays if there is no report yet.
    if (position != std::string::npos) {
      std::istringstream{text.substr(position + label.size())} >> missed;
    }
    return missed;
  };
  const auto median_duration = [&](std::string_view ecu) {
    const std::string label = "Duration:          p50 ";
    const auto text = control({"inspect", ecu}).out;
    const auto position = text.find(label);
    double milliseconds = -1;
    EXPECT_NE(position, std::string::npos) << text;
    if (position != std::string::npos) {
      std::istringstream{text.substr(position + label.size())} >> milliseconds;
    }
    return milliseconds;
  };
  EXPECT_TRUE(observe_until([&] { return missed_deadlines() >= 100; }));
  // Most cycles now take at least as long as the fault. The safety ECU is not slowed down.
  EXPECT_GE(median_duration("braking"), 12.0);
  EXPECT_LT(median_duration("safety"), 5.0);

  EXPECT_EQ(control({"shutdown"}).status, cli::exit_success);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(CliProcessTest, RecordsTheRun) {
  const std::string path = ::testing::TempDir() + "zerometal_recording_" + interface() + ".log";
  std::filesystem::remove(path);
  const LogTime before = log_time_now();
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", interface(), "--record", path}};
  ASSERT_TRUE(observe_all_operational());
  ASSERT_EQ(control({"fault", "braking", "crash"}).status, cli::exit_success);
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId::propulsion, EcuState::safe_state); }));
  ASSERT_EQ(control({"shutdown"}).status, cli::exit_success);
  EXPECT_EQ(wait_for_exit(boot), success);
  const LogTime after = log_time_now();

  std::set<EcuId> started;
  std::optional<SafeStateRequest> recorded_request;
  std::ifstream file{path};
  for (std::string line; std::getline(file, line);) {
    const auto entry = parse_log_line(line);
    ASSERT_TRUE(entry.has_value()) << line;
    // Not compared with the line before: frames sent at the same moment can arrive out of order.
    EXPECT_TRUE(entry->time >= before && entry->time <= after) << line;
    if (const auto heartbeat = decode_heartbeat(entry->frame); heartbeat && heartbeat->sequence == 0) {
      started.insert(heartbeat->sender);  // Recorded from the very first heartbeat.
    } else if (const auto request = decode_safe_state_request(entry->frame)) {
      recorded_request = request;
    }
  }
  EXPECT_EQ(started, (std::set{EcuId::safety, EcuId::braking, EcuId::propulsion}));
  EXPECT_EQ(recorded_request,
            (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}));

  // A second run does not overwrite the first.
  const auto size = std::filesystem::file_size(path);
  ChildProcess again{ZEROMETAL_CLI, {"boot", "--interface", interface(), "--record", path}};
  EXPECT_EQ(wait_for_exit(again), failure);
  EXPECT_EQ(std::filesystem::file_size(path), size);
  std::filesystem::remove(path);
}

TEST_F(CliProcessTest, LogsEvents) {
  const std::string path = ::testing::TempDir() + "zerometal_events_" + interface() + ".jsonl";
  const std::string recording = path + ".log";
  std::filesystem::remove(path);
  std::filesystem::remove(recording);
  ChildProcess boot{ZEROMETAL_CLI,
                    {"boot", "--interface", interface(), "--events", path, "--record", recording}};
  ASSERT_TRUE(observe_all_operational());
  ASSERT_EQ(control({"fault", "propulsion", "overrun=12ms"}).status, cli::exit_success);
  ASSERT_EQ(control({"fault", "braking", "crash"}).status, cli::exit_success);
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId::propulsion, EcuState::safe_state); }));
  ASSERT_EQ(control({"shutdown"}).status, cli::exit_success);
  EXPECT_EQ(wait_for_exit(boot), success);

  std::vector<nlohmann::json> events;
  std::ifstream file{path};
  for (std::string line; std::getline(file, line);) {
    events.push_back(nlohmann::json::parse(line));
  }
  // The position of the first event with these values.
  const auto position = [&](const nlohmann::json& values) {
    const auto found = std::ranges::find_if(events, [&](const nlohmann::json& event) {
      return std::ranges::all_of(values.items(), [&](const auto& item) {
        return event.contains(item.key()) && event.at(item.key()) == item.value();
      });
    });
    EXPECT_NE(found, events.end()) << values;
    return found - events.begin();
  };
  const auto started = position({{"event", "ecu_started"}, {"ecu", "braking"}, {"id", 2}});
  const auto operational = position({{"ecu", "braking"}, {"state", "operational"}});
  const auto crash = position({{"event", "fault_injected"}, {"ecu", "braking"}, {"fault", "crash"}});
  const auto ended = position({{"event", "ecu_ended"}, {"ecu", "braking"}, {"signal", 9}});
  const auto request =
      position({{"event", "safe_state_requested"}, {"ecu", "braking"}, {"cause", "heartbeat timeout"}});
  const auto safe_state = position({{"ecu", "propulsion"}, {"state", "safe state"}});
  const auto stopped = position({{"event", "ecu_ended"}, {"ecu", "propulsion"}, {"status", 0}});
  ASSERT_FALSE(::testing::Test::HasFailure());
  EXPECT_EQ(position({{"event", "run_started"}, {"interface", interface()}}), 0);
  EXPECT_LT(started, operational);
  EXPECT_LT(operational, crash);
  EXPECT_LT(crash, ended);
  EXPECT_LT(crash, request);
  EXPECT_LT(request, safe_state);
  EXPECT_LT(safe_state, stopped);
  EXPECT_EQ(position({{"event", "run_ended"}, {"clean", true}}), std::ssize(events) - 1);

  // Every ECU has one, also the one that was killed.
  for (const std::string ecu : {"safety", "braking", "propulsion"}) {
    const auto& timing =
        events[static_cast<std::size_t>(position({{"event", "cycles_timed"}, {"ecu", ecu}}))];
    EXPECT_GT(timing.at("cycles"), 0) << ecu;
    EXPECT_LE(timing.at("duration_us").at("p50"), timing.at("duration_us").at("max")) << ecu;
  }
  EXPECT_LT(ended, position({{"event", "cycles_timed"}, {"ecu", "braking"}}));

  // Each event counts the deadlines missed since the one before.
  position({{"event", "fault_injected"}, {"ecu", "propulsion"}, {"fault", "overrun=12ms"}});
  std::uint64_t missed = 0;
  for (const auto& event : events) {
    if (event.at("event") == "deadlines_missed" && event.at("ecu") == "propulsion") {
      missed += event.at("count").get<std::uint64_t>();
      EXPECT_EQ(event.at("total"), missed);
    }
  }
  EXPECT_GT(missed, 0U);

  // The times are on the same clock as those of a recording.
  std::ifstream recorded{recording};
  std::optional<LogTime> request_time;
  for (std::string line; !request_time && std::getline(recorded, line);) {
    const auto entry = parse_log_line(line);
    if (entry && decode_safe_state_request(entry->frame)) {
      request_time = entry->time;
    }
  }
  ASSERT_TRUE(request_time.has_value());
  const std::chrono::duration<double> logged{
      events[static_cast<std::size_t>(request)].at("time").get<double>()};
  EXPECT_EQ(std::chrono::round<std::chrono::microseconds>(logged), request_time->time_since_epoch());

  std::filesystem::remove(path);
  std::filesystem::remove(recording);
}

TEST_F(CliProcessTest, TracePrintsFramesAsTheyArrive) {
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", interface()}};
  ASSERT_TRUE(observe_all_operational());

  const auto trace = control({"trace", "--duration", "200ms"});
  EXPECT_EQ(trace.status, cli::exit_success) << trace.err;
  for (const std::string name : {"safety", "braking", "propulsion"}) {
    EXPECT_NE(trace.out.find("  " + name + " "), std::string::npos) << trace.out;
  }
  EXPECT_NE(trace.out.find(", operational\n"), std::string::npos) << trace.out;

  EXPECT_EQ(control({"shutdown"}).status, cli::exit_success);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(CliProcessTest, MissingInterfaceIsAnError) {
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", "zm-missing"}};
  EXPECT_EQ(wait_for_exit(boot), failure);

  ChildProcess status{ZEROMETAL_CLI, {"status", "--interface", "zm-missing"}};
  EXPECT_EQ(wait_for_exit(status), failure);
}

TEST_F(CliProcessTest, LosingBrakesMakesTheVehicleStopLater) {
  const std::filesystem::path directory = ::testing::TempDir() + "zerometal_drive_" + interface();
  const std::string events = directory.string() + ".jsonl";
  std::filesystem::remove_all(directory);
  std::filesystem::remove(events);
  // With a longer timeout, as a pause of the machine would otherwise stop the vehicle early. The remaining
  // brakes are fully applied when the crash is noticed, so the distance does not depend on it.
  const std::string config = directory.string() + ".json";
  std::ostringstream vehicle;
  vehicle << std::ifstream{ZEROMETAL_CONFIGS "/emergency-stop.json"}.rdbuf();
  std::ofstream{config} << R"({"timeouts": {"heartbeat": "300ms"},)" << vehicle.str().substr(1);
  SocketCanTransport bus{interface()};
  // The driver brakes at 3 s.
  ChildProcess boot{ZEROMETAL_CLI,
                    {"boot", config, "--interface", interface(), "--fault", "crash:rear-brakes@3100ms",
                     "--events", events, "--capture", directory.string()}};
  bool stopped = false;
  ASSERT_TRUE(observe_until(
      [&] {
        for (auto frame = bus.receive(); frame && !stopped; frame = bus.receive()) {
          const auto motion = decode_vehicle_motion(*frame);
          stopped = motion && motion->speed == 0;
        }
        return stopped;
      },
      10s));
  // Gives boot time to read the last frame as well.
  std::this_thread::sleep_for(200ms);
  boot.signal(SIGINT);
  // The file requires the vehicle to stop within 15 m.
  const auto status = wait_for_exit(boot);
  EXPECT_TRUE(status == failure || status == inconclusive);

  std::vector<bool> checks;
  double braking_distance = 0;
  std::ifstream file{events};
  for (std::string line; std::getline(file, line);) {
    const auto event = nlohmann::json::parse(line);
    if (event.at("event") == "vehicle_stopped") {
      braking_distance = event.at("braking_distance_mm").get<double>() / 1000;
    } else if (event.at("event") == "check_evaluated") {
      checks.push_back(event.at("passed").get<bool>());
    }
  }
  EXPECT_EQ(checks, std::vector{false});
  // About 13 m with all brakes, see driving_test.cpp.
  EXPECT_GT(braking_distance, 17);
  EXPECT_LT(braking_distance, 28);

  for (const std::string ecu : {"plant", "front-brakes", "propulsion"}) {
    ChildProcess replay{ZEROMETAL_CLI, {"replay", (directory / (ecu + ".capture")).string()}};
    EXPECT_EQ(wait_for_exit(replay), success) << ecu;
  }
  std::filesystem::remove_all(directory);
  std::filesystem::remove(events);
  std::filesystem::remove(config);
}

class ConfiguredVehicleTest : public CliProcessTest {
 protected:
  void TearDown() override {
    std::error_code ignored;
    std::filesystem::remove(path(), ignored);
  }

  /// Writes a configuration for the interface under test, with a safety ECU, two brakes and `more` keys.
  void write_config(const std::string& more) const {
    std::ofstream{path()} << R"({"interface": ")" << interface() << R"(", "ecus": [
      {"name": "monitor", "id": 20, "controller": "safety"},
      {"name": "front", "id": 21, "controller": "braking"},
      {"name": "rear", "id": 22, "controller": "braking"}], )"
                          << more << "}";
  }

  /// Differs between test runs in progress, which use different interfaces.
  [[nodiscard]] std::string path() const {
    return ::testing::TempDir() + "zerometal_vehicle_" + interface() + ".json";
  }

  bool observe_all_in(EcuState state) {
    return observe_until([&] {
      return in_state(EcuId{20}, state) && in_state(EcuId{21}, state) && in_state(EcuId{22}, state);
    });
  }
};

TEST_F(ConfiguredVehicleTest, RunsTheEcusInTheFile) {
  write_config(R"("faults": ["mute:rear@1s"])");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};
  ASSERT_TRUE(observe_all_in(EcuState::operational));

  const std::string file = path();
  const std::vector<std::string_view> args{"status", file};
  std::ostringstream out;
  std::ostringstream err;
  EXPECT_EQ(cli::run(args, out, err), cli::exit_success) << out.str() << err.str();
  EXPECT_NE(out.str().find("\nrear     operational"), std::string::npos) << out.str();

  EXPECT_TRUE(observe_until([&] { return in_state(EcuId{21}, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId{22}}));
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(ConfiguredVehicleTest, LosingTheSafetyEcuPutsTheOthersInSafeState) {
  write_config(R"("faults": ["crash:monitor@500ms"])");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};
  ASSERT_TRUE(observe_all_in(EcuState::operational));

  EXPECT_TRUE(observe_until([&] {
    return in_state(EcuId{21}, EcuState::safe_state) && in_state(EcuId{22}, EcuState::safe_state);
  }));
  EXPECT_EQ(request(), std::nullopt);
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(ConfiguredVehicleTest, PassesTheTimeoutsToTheEcus) {
  // With the default timeout of 60 ms, this delay leads to a safe state; see PersistentFaultTest.
  write_config(
      R"("duration": "1s", "timeouts": {"heartbeat": "600ms"}, "faults": ["delay:rear@300ms=200ms"])");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};
  ASSERT_TRUE(observe_all_in(EcuState::operational));

  EXPECT_EQ(wait_for_exit(boot), success);
  EXPECT_EQ(request(), std::nullopt);
  EXPECT_TRUE(in_state(EcuId{20}, EcuState::operational));
}

TEST_F(ConfiguredVehicleTest, ChecksDecideTheExitStatus) {
  // With a longer timeout, so that a short pause of the machine does not lead to the safe state.
  write_config(R"("duration": "2s", "timeouts": {"heartbeat": "300ms"}, "faults": ["crash:rear@1s"])");
  const auto run = [&](const std::string& check) {
    return repeat_if_inconclusive([&] {
      ChildProcess boot{ZEROMETAL_CLI, {"boot", path(), "--check", check}};
      return wait_for_exit(boot);
    });
  };
  EXPECT_EQ(run("safe-state-within=900ms"), success);
  EXPECT_EQ(run("safe-state-within=100ms"), failure);
  EXPECT_EQ(run("stays-operational"), failure);
  // There is no plant in this vehicle.
  EXPECT_EQ(run("stops-within=100m"), failure);
}

/// A process that `boot` does not start stands in for an ECU on a board.
class ExternalEcuTest : public ConfiguredVehicleTest {
 protected:
  void SetUp() override {
    ConfiguredVehicleTest::SetUp();
    std::filesystem::remove(events_path());
  }

  void TearDown() override {
    ConfiguredVehicleTest::TearDown();
    std::error_code ignored;
    std::filesystem::remove(events_path(), ignored);
  }

  void write_config_with(const std::string& more) const {
    std::ofstream{path()} << R"({"interface": ")" << interface() << R"(", "ecus": [
      {"name": "monitor", "id": 20, "controller": "safety"},
      {"name": "front", "id": 21, "controller": "braking"},
      {"name": "board", "id": 22, "external": true}], )"
                          << more << "}";
  }

  /// Waits for the safety ECU for longer than any of these tests takes.
  [[nodiscard]] ChildProcess start_board() const {
    return ChildProcess{ZEROMETAL_BRAKING_ECU,
                        {interface(), "--id", "22", "--name", "board", "--monitor", "20", "--startup-timeout",
                         "60s", "--heartbeat-timeout", "300ms"}};
  }

  [[nodiscard]] std::string events_path() const {
    return ::testing::TempDir() + "zerometal_external_" + interface() + ".jsonl";
  }

  /// The names of the events of the board, with the states that it entered.
  [[nodiscard]] std::vector<std::string> board_events() const {
    std::vector<std::string> result;
    std::ifstream file{events_path()};
    for (std::string line; std::getline(file, line);) {
      const auto event = nlohmann::json::parse(line);
      if (event.value("ecu", "") == "board") {
        result.push_back(event.at("event").get<std::string>() +
                         (event.contains("state") ? " " + event.at("state").get<std::string>() : ""));
      }
    }
    return result;
  }
};

TEST_F(ExternalEcuTest, CanBeConnectedLaterAndLost) {
  write_config_with(R"("timeouts": {"startup": "30s", "heartbeat": "300ms"})");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path(), "--events", events_path()}};
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId{21}, EcuState::operational); }));
  EXPECT_FALSE(in_state(EcuId{20}, EcuState::operational));

  auto board = start_board();
  ASSERT_TRUE(observe_all_in(EcuState::operational));

  // As if its power was cut.
  board.signal(SIGKILL);
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId{21}, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId{22}}));

  // What happens to an ECU that `boot` did not start does not make the run fail.
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
  const auto events = board_events();
  ASSERT_FALSE(events.empty());
  // Whether it sent a heartbeat before it heard the safety ECU depends on timing.
  const std::vector<std::string> expected{"state_entered operational", "safe_state_requested"};
  EXPECT_EQ(std::vector(events.begin() + (events.front() == "state_entered starting" ? 1 : 0), events.end()),
            expected);
}

TEST_F(ExternalEcuTest, MayRunBeforeAndAfterTheVehicle) {
  write_config_with(
      R"("duration": "1s", "timeouts": {"heartbeat": "300ms"}, "checks": ["stays-operational"])");
  auto board = start_board();
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId{22}, EcuState::starting); }));

  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};
  EXPECT_EQ(wait_for_exit(boot), success);
  EXPECT_EQ(board.poll(), std::nullopt);

  board.signal(SIGTERM);
  EXPECT_EQ(wait_for_exit(board), success);
}

TEST_F(ExternalEcuTest, IsMissedIfItNeverAppears) {
  write_config_with(R"("duration": "1s", "checks": ["stays-operational"])");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};

  const auto status = wait_for_exit(boot);
  EXPECT_TRUE(status == failure || status == inconclusive);
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::startup_timeout, .ecu = EcuId{22}}));
}

TEST_F(ExternalEcuTest, DoesNotHideAnotherVehicle) {
  write_config_with(R"("duration": "1s")");
  ChildProcess other{ZEROMETAL_CLI, {"boot", "--interface", interface()}};
  ASSERT_TRUE(observe_all_operational());

  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};
  EXPECT_EQ(wait_for_exit(boot), failure);
  other.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(other), success);
}

TEST_F(ExternalEcuTest, CannotBeGivenFaults) {
  write_config_with(R"("timeouts": {"startup": "30s"})");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId{21}, EcuState::operational); }));

  const auto inspect = control({"inspect", "board"});
  EXPECT_EQ(inspect.status, cli::exit_success) << inspect.err;
  EXPECT_NE(inspect.out.find("external"), std::string::npos) << inspect.out;
  for (const std::string_view fault : {"crash", "mute"}) {
    const auto result = control({"fault", "board", fault});
    EXPECT_EQ(result.status, cli::exit_failure);
    EXPECT_EQ(result.err, "zerometal: board is external, so faults cannot be injected into it\n");
  }

  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
}

class CustomProgramTest : public ConfiguredVehicleTest {
 protected:
  void write_config_with(const std::string& program, const std::string& faults) const {
    std::ofstream{path()} << R"({"interface": ")" << interface() << R"(", "faults": [)" << faults
                          << R"(], "ecus": [
      {"name": "monitor", "id": 20, "controller": "safety"},
      {"name": "front", "id": 21, "controller": "braking"},
      {"name": "cruise", "id": 23, "program": ")"
                          << ZEROMETAL_CRUISE_CONTROL << R"("},
      {"name": "sensor", "id": 22, "program": ")"
                          << program << "\"}]}";
  }
};

TEST_F(CustomProgramTest, TakesPartInTheVehicle) {
  write_config_with(ZEROMETAL_SPEED_SENSOR, R"("mute:sensor@1s")");
  SocketCanTransport bus{interface()};
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};
  ASSERT_TRUE(observe_all_in(EcuState::operational));
  EXPECT_TRUE(observe_until([&] {
    const auto frame = bus.receive();
    return frame && decode_sensor_value(*frame);
  }));

  EXPECT_TRUE(observe_until([&] { return in_state(EcuId{21}, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId{22}}));
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(CustomProgramTest, EveryCaptureReplaysTheSame) {
  const std::filesystem::path directory = ::testing::TempDir() + "zerometal_captures_" + interface();
  std::filesystem::remove_all(directory);
  // Faults that act on what an ECU sends, on when its cycles run, and on its process.
  write_config_with(ZEROMETAL_SPEED_SENSOR,
                    R"("freeze:sensor@400ms", "overrun:front@200ms=12ms", "drop:cruise@300ms=10%")");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path(), "--capture", directory.string()}};
  ASSERT_TRUE(observe_all_in(EcuState::operational));
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId{23}, EcuState::safe_state); }));
  ASSERT_EQ(control({"fault", "sensor", "crash"}).status, cli::exit_success);
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId{21}, EcuState::safe_state); }));
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);

  const auto capture = [&](const std::string& ecu) { return (directory / (ecu + ".capture")).string(); };
  for (const std::string ecu : {"monitor", "front", "cruise", "sensor"}) {
    ChildProcess replay{ZEROMETAL_CLI, {"replay", capture(ecu)}};
    EXPECT_EQ(wait_for_exit(replay), success) << ecu;
  }
  // Another controller does something else, as this one never requests a safe state.
  ChildProcess other{ZEROMETAL_CLI, {"replay", capture("monitor"), "--program", ZEROMETAL_BRAKING_ECU}};
  EXPECT_EQ(wait_for_exit(other), failure);
  ChildProcess missing{ZEROMETAL_CLI, {"replay", capture("steering")}};
  EXPECT_EQ(wait_for_exit(missing), failure);

  // A second run does not overwrite the first.
  ChildProcess again{ZEROMETAL_CLI, {"boot", path(), "--capture", directory.string()}};
  EXPECT_EQ(wait_for_exit(again), failure);
  std::filesystem::remove_all(directory);
}

TEST_F(CustomProgramTest, WatchesTheSafetyEcu) {
  write_config_with(ZEROMETAL_SPEED_SENSOR, R"("crash:monitor@500ms")");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};
  ASSERT_TRUE(observe_all_in(EcuState::operational));

  EXPECT_TRUE(observe_until([&] { return in_state(EcuId{22}, EcuState::safe_state); }));
  EXPECT_EQ(request(), std::nullopt);
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(CustomProgramTest, FrozenValueAffectsOnlyTheEcuThatUsesIt) {
  write_config_with(ZEROMETAL_SPEED_SENSOR, R"("freeze:sensor@1s")");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};
  ASSERT_TRUE(observe_all_in(EcuState::operational));
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId{23}, EcuState::operational); }));

  ASSERT_TRUE(observe_until([&] { return in_state(EcuId{23}, EcuState::safe_state); }));
  // Long enough for the others to react, if they were going to.
  observe_until([] { return false; }, 200ms);
  EXPECT_EQ(request(), std::nullopt);
  for (const auto id : {EcuId{20}, EcuId{21}, EcuId{22}}) {
    EXPECT_TRUE(in_state(id, EcuState::operational));
  }
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(CustomProgramTest, MissingProgramIsAnError) {
  write_config_with("missing-program", "");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path()}};
  EXPECT_EQ(wait_for_exit(boot), failure);
}

class PersistentFaultTest : public CliProcessTest, public ::testing::WithParamInterface<std::string> {};

TEST_P(PersistentFaultTest, LeadsToSafeState) {
  // No duration: an ECU that starts late also injects its fault late, perhaps after the end of a short run.
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", interface(), "--fault", GetParam()}};
  ASSERT_TRUE(observe_all_operational());
  ASSERT_EQ(request(), std::nullopt);

  EXPECT_TRUE(observe_until([&] { return in_state(EcuId::propulsion, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}));
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
}

INSTANTIATE_TEST_SUITE_P(Cli, PersistentFaultTest,
                         ::testing::Values("drop:braking@500ms=100%", "malform:braking@500ms=100%",
                                           "delay:braking@500ms=200ms", "overrun:braking@500ms=100ms",
                                           "overrun:braking@500ms=3600s"),
                         [](const auto& test) {
                           const auto kind = test.param.substr(0, test.param.find(':'));
                           return test.param.ends_with("=3600s") ? "hang" : kind;
                         });

}  // namespace
