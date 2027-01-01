// Runs the bundled ECU executables as processes on the interface named by ZEROMETAL_TEST_CAN_INTERFACE.

#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "can_bus_test.hpp"
#include "describe_exits.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/runtime.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

EcuProcessSpec ecu(const std::string& name, const std::string& executable, const std::string& interface) {
  return {.name = name, .executable = executable, .arguments = {interface}};
}

using EcuProcessTest = zerometal::testing::CanBusTest;

TEST_F(EcuProcessTest, KillingBrakingLeadsToSafeState) {
  Runtime runtime{{ecu("safety", ZEROMETAL_SAFETY_ECU, interface()),
                   ecu("braking", ZEROMETAL_BRAKING_ECU, interface()),
                   ecu("propulsion", ZEROMETAL_PROPULSION_ECU, interface())}};
  ASSERT_TRUE(observe_all_operational());
  ASSERT_EQ(request(), std::nullopt);

  runtime.signal("braking", SIGKILL);

  ASSERT_TRUE(observe_until([&] { return in_state(EcuId::propulsion, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}));

  EXPECT_EQ(zerometal::testing::describe(runtime.shutdown(5s)),
            (std::map<std::string, std::string>{
                {"safety", "exit 0"}, {"braking", "signal 9"}, {"propulsion", "exit 0"}}));
}

TEST_F(EcuProcessTest, FailsOnMissingInterface) {
  Runtime runtime{{ecu("braking", ZEROMETAL_BRAKING_ECU, "zm-missing")}};
  std::vector<EcuExit> exits;
  ASSERT_TRUE(observe_until([&] {
    exits = runtime.poll();
    return !exits.empty();
  }));

  EXPECT_EQ(zerometal::testing::describe(exits), (std::map<std::string, std::string>{{"braking", "exit 1"}}));
}

TEST_F(EcuProcessTest, RejectsInvalidArguments) {
  Runtime runtime{
      {{.name = "option", .executable = ZEROMETAL_BRAKING_ECU, .arguments = {interface(), "--x", "1s"}},
       {.name = "time",
        .executable = ZEROMETAL_BRAKING_ECU,
        .arguments = {interface(), "--fault", "mute@soon"}},
       {.name = "crash",
        .executable = ZEROMETAL_BRAKING_ECU,
        .arguments = {interface(), "--fault", "crash@1s"}},
       {.name = "id", .executable = ZEROMETAL_BRAKING_ECU, .arguments = {interface(), "--id", "0"}},
       {.name = "monitor",
        .executable = ZEROMETAL_BRAKING_ECU,
        .arguments = {interface(), "--monitor", "256"}},
       {.name = "timeout",
        .executable = ZEROMETAL_BRAKING_ECU,
        .arguments = {interface(), "--heartbeat-timeout", "60"}},
       {.name = "control",
        .executable = ZEROMETAL_BRAKING_ECU,
        .arguments = {interface(), "--control-fd", "-1"}},
       {.name = "value", .executable = ZEROMETAL_BRAKING_ECU, .arguments = {interface(), "--id"}}}};
  std::vector<EcuExit> exits;
  ASSERT_TRUE(observe_until([&] {
    for (const auto& exit : runtime.poll()) {
      exits.push_back(exit);
    }
    return exits.size() == 8;
  }));

  EXPECT_EQ(zerometal::testing::describe(exits), (std::map<std::string, std::string>{{"option", "exit 2"},
                                                                                     {"time", "exit 2"},
                                                                                     {"crash", "exit 2"},
                                                                                     {"id", "exit 2"},
                                                                                     {"monitor", "exit 2"},
                                                                                     {"timeout", "exit 2"},
                                                                                     {"value", "exit 2"},
                                                                                     {"control", "exit 2"}}));
}

}  // namespace
