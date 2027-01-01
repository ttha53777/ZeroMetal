// Runs the zerometal executable on the interface named by ZEROMETAL_TEST_CAN_INTERFACE.

#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "can_bus_test.hpp"
#include "cli.hpp"
#include "zerometal/can_log.hpp"
#include "zerometal/child_process.hpp"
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
  EXPECT_TRUE(observe_until([&] { return missed_deadlines() >= 100; }));

  EXPECT_EQ(control({"shutdown"}).status, cli::exit_success);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(CliProcessTest, RecordsTheRun) {
  const std::string path = ::testing::TempDir() + "zerometal_recording_" + interface() + ".log";
  std::filesystem::remove(path);
  const auto now = [] {
    return std::chrono::time_point_cast<std::chrono::microseconds>(std::chrono::system_clock::now());
  };
  const LogTime before = now();
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", interface(), "--record", path}};
  ASSERT_TRUE(observe_all_operational());
  ASSERT_EQ(control({"fault", "braking", "crash"}).status, cli::exit_success);
  ASSERT_TRUE(observe_until([&] { return in_state(EcuId::propulsion, EcuState::safe_state); }));
  ASSERT_EQ(control({"shutdown"}).status, cli::exit_success);
  EXPECT_EQ(wait_for_exit(boot), success);
  const LogTime after = now();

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
