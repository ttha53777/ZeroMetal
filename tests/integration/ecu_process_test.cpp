// Runs the bundled ECU executables as processes on the interface named by ZEROMETAL_TEST_CAN_INTERFACE.

#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "describe_exits.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/runtime.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

EcuProcessSpec ecu(const std::string& name, const std::string& executable, const std::string& interface) {
  return {.name = name, .executable = executable, .arguments = {interface}};
}

class EcuProcessTest : public ::testing::Test {
 protected:
  void SetUp() override {
    const char* const name = std::getenv("ZEROMETAL_TEST_CAN_INTERFACE");  // NOLINT(concurrency-mt-unsafe)
    if (name == nullptr) {
      GTEST_SKIP() << "ZEROMETAL_TEST_CAN_INTERFACE is not set";
    }
    interface_ = name;
    bus_.emplace(interface_);
  }

  /// Reads the bus until `done` returns true, for at most five seconds.
  bool observe_until(const std::function<bool()>& done) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!done()) {
      if (std::chrono::steady_clock::now() >= deadline) {
        return false;
      }
      const auto frame = bus_->receive();
      if (!frame) {
        std::this_thread::sleep_for(1ms);
      } else if (const auto heartbeat = decode_heartbeat(*frame)) {
        states_[heartbeat->sender] = heartbeat->state;
      } else if (const auto request = decode_safe_state_request(*frame)) {
        request_ = request;
      }
    }
    return true;
  }

  [[nodiscard]] bool in_state(EcuId ecu, EcuState state) const {
    const auto entry = states_.find(ecu);
    return entry != states_.end() && entry->second == state;
  }

  [[nodiscard]] const std::string& interface() const { return interface_; }
  [[nodiscard]] const std::optional<SafeStateRequest>& request() const { return request_; }

 private:
  std::string interface_;
  std::optional<SocketCanTransport> bus_;
  std::map<EcuId, EcuState> states_;
  std::optional<SafeStateRequest> request_;
};

TEST_F(EcuProcessTest, KillingBrakingLeadsToSafeState) {
  Runtime runtime{{ecu("safety", ZEROMETAL_SAFETY_ECU, interface()),
                   ecu("braking", ZEROMETAL_BRAKING_ECU, interface()),
                   ecu("propulsion", ZEROMETAL_PROPULSION_ECU, interface())}};
  ASSERT_TRUE(observe_until([&] {
    return in_state(EcuId::safety, EcuState::operational) &&
           in_state(EcuId::braking, EcuState::operational) &&
           in_state(EcuId::propulsion, EcuState::operational);
  }));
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

}  // namespace
