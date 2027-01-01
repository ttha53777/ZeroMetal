// End-to-end test of the acceptance criteria of milestone 1 in docs/roadmap.md. Runs the zerometal
// executable on the interface named by ZEROMETAL_TEST_CAN_INTERFACE and judges it only by the frames on
// the bus, its exit status and the processes it leaves behind.

#include <gtest/gtest.h>
#include <sys/prctl.h>
#include <sys/wait.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <optional>
#include <string>

#include "can_bus_test.hpp"
#include "zerometal/child_process.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

constexpr ExitStatus success{.signaled = false, .value = 0};

class MilestoneTest : public zerometal::testing::CanBusTest {
 protected:
  void SetUp() override {
    CanBusTest::SetUp();
    // Processes orphaned by boot become children of this one, where they can be seen.
    ASSERT_EQ(::prctl(PR_SET_CHILD_SUBREAPER, 1), 0);  // NOLINT(cppcoreguidelines-pro-type-vararg)
  }

  /// True if nothing started by boot is left, running or waiting to be reaped.
  static bool no_processes_remain() { return ::waitpid(-1, nullptr, WNOHANG) == -1 && errno == ECHILD; }

  [[nodiscard]] bool any_in_safe_state() const {
    return in_state(EcuId::safety, EcuState::safe_state) || in_state(EcuId::braking, EcuState::safe_state) ||
           in_state(EcuId::propulsion, EcuState::safe_state);
  }
};

struct Scenario {
  std::string kind;
  std::string name;
  EcuId ecu;
  EcuId survivor;
};

class MilestoneFaultTest : public MilestoneTest, public ::testing::WithParamInterface<Scenario> {};

TEST_P(MilestoneFaultTest, LeadsToSafeStateRequest) {
  const auto& [kind, name, ecu, survivor] = GetParam();
  ChildProcess boot{ZEROMETAL_CLI,
                    {"boot", "--interface", interface(), "--fault", kind + ":" + name + "@500ms"}};
  ASSERT_TRUE(observe_all_operational());
  ASSERT_EQ(request(), std::nullopt);

  ASSERT_TRUE(observe_until([&] { return request().has_value(); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = ecu}));
  EXPECT_TRUE(observe_until([&] {
    return in_state(EcuId::safety, EcuState::safe_state) && in_state(survivor, EcuState::safe_state);
  }));

  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
  // The bus never hears that a muted ECU entered its safe state as well.
  EXPECT_TRUE(in_state(ecu, EcuState::operational));
  EXPECT_TRUE(no_processes_remain());
}

INSTANTIATE_TEST_SUITE_P(
    Milestone, MilestoneFaultTest,
    ::testing::Values(
        Scenario{.kind = "crash", .name = "braking", .ecu = EcuId::braking, .survivor = EcuId::propulsion},
        Scenario{.kind = "mute", .name = "braking", .ecu = EcuId::braking, .survivor = EcuId::propulsion},
        Scenario{.kind = "crash", .name = "propulsion", .ecu = EcuId::propulsion, .survivor = EcuId::braking},
        Scenario{.kind = "mute", .name = "propulsion", .ecu = EcuId::propulsion, .survivor = EcuId::braking}),
    [](const auto& test) { return test.param.kind + "_" + test.param.name; });

TEST_F(MilestoneTest, ThirtySecondsWithoutFaultsProduceNoRequest) {
  ChildProcess boot{ZEROMETAL_CLI, {"boot", "--interface", interface(), "--duration", "30s"}};
  ASSERT_TRUE(observe_all_operational());

  std::optional<ExitStatus> status;
  ASSERT_TRUE(observe_until(
      [&] {
        status = boot.poll();
        return status || request() || any_in_safe_state();
      },
      40s));

  EXPECT_EQ(request(), std::nullopt);
  EXPECT_FALSE(any_in_safe_state());
  EXPECT_EQ(status, success);
  EXPECT_TRUE(no_processes_remain());
}

}  // namespace
