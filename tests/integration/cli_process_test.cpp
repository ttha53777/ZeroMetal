// Runs the zerometal executable on the interface named by ZEROMETAL_TEST_CAN_INTERFACE.

#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "can_bus_test.hpp"
#include "cli.hpp"
#include "zerometal/child_process.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

constexpr ExitStatus success{.signaled = false, .value = cli::exit_success};
constexpr ExitStatus failure{.signaled = false, .value = cli::exit_failure};

class CliProcessTest : public zerometal::testing::CanBusTest {
 protected:
  std::optional<ExitStatus> wait_for_exit(ChildProcess& process) {
    std::optional<ExitStatus> status;
    observe_until([&] { return (status = process.poll()).has_value(); });
    return status;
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

TEST_F(CliProcessTest, InjectedCrashLeadsToSafeState) {
  ChildProcess boot{
      ZEROMETAL_CLI,
      {"boot", "--interface", interface(), "--duration", "1s", "--fault", "crash:braking@500ms"}};
  ASSERT_TRUE(observe_all_operational());
  ASSERT_EQ(request(), std::nullopt);

  ASSERT_TRUE(observe_until([&] { return in_state(EcuId::propulsion, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}));
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(CliProcessTest, InjectedMuteLeadsToSafeState) {
  ChildProcess boot{
      ZEROMETAL_CLI,
      {"boot", "--interface", interface(), "--duration", "1s", "--fault", "mute:braking@500ms"}};
  ASSERT_TRUE(observe_all_operational());
  ASSERT_EQ(request(), std::nullopt);

  ASSERT_TRUE(observe_until([&] { return in_state(EcuId::propulsion, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}));

  // Success means that every process ran to the end. Braking entered its safe state too, but the bus
  // never heard of it.
  EXPECT_EQ(wait_for_exit(boot), success);
  EXPECT_TRUE(in_state(EcuId::braking, EcuState::operational));
}

TEST_F(CliProcessTest, MissingInterfaceIsAnError) {
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", "zm-missing"}};
  EXPECT_EQ(wait_for_exit(boot), failure);

  ChildProcess status{ZEROMETAL_CLI, {"status", "--interface", "zm-missing"}};
  EXPECT_EQ(wait_for_exit(status), failure);
}

}  // namespace
