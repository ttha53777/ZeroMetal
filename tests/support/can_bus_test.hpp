#pragma once

#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <thread>

#include "zerometal/protocol.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal::testing {

/// Observes the bus named by ZEROMETAL_TEST_CAN_INTERFACE; tests are skipped if it is not set.
class CanBusTest : public ::testing::Test {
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
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
    while (!done()) {
      if (std::chrono::steady_clock::now() >= deadline) {
        return false;
      }
      const auto frame = bus_->receive();
      if (!frame) {
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
      } else if (const auto heartbeat = decode_heartbeat(*frame)) {
        states_[heartbeat->sender] = heartbeat->state;
      } else if (const auto request = decode_safe_state_request(*frame)) {
        request_ = request;
      }
    }
    return true;
  }

  bool observe_all_operational() {
    return observe_until([&] {
      return in_state(EcuId::safety, EcuState::operational) &&
             in_state(EcuId::braking, EcuState::operational) &&
             in_state(EcuId::propulsion, EcuState::operational);
    });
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

}  // namespace zerometal::testing
