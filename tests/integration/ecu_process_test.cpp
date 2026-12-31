// Runs the bundled ECU executables as processes on the interface named by ZEROMETAL_TEST_CAN_INTERFACE.

#include <gtest/gtest.h>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <system_error>
#include <thread>

#include "zerometal/protocol.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

/// Child process that is killed and reaped when it goes out of scope.
class Process {
 public:
  Process(std::string path, std::string argument) {
    std::array<char*, 3> arguments{path.data(), argument.data(), nullptr};
    const int error = ::posix_spawn(&pid_, path.c_str(), nullptr, nullptr, arguments.data(), environ);
    if (error != 0) {
      throw std::system_error{error, std::system_category(), "cannot start " + path};
    }
  }
  Process(const Process&) = delete;
  Process& operator=(const Process&) = delete;
  Process(Process&&) = delete;
  Process& operator=(Process&&) = delete;
  ~Process() {
    if (!status_) {
      ::kill(pid_, SIGKILL);
      ::waitpid(pid_, nullptr, 0);
    }
  }

  void signal(int number) const { ::kill(pid_, number); }

  /// Waits up to five seconds for the process to end and returns its wait status.
  std::optional<int> wait() {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!status_ && std::chrono::steady_clock::now() < deadline) {
      int status = 0;
      if (::waitpid(pid_, &status, WNOHANG) == pid_) {
        status_ = status;
      } else {
        std::this_thread::sleep_for(1ms);
      }
    }
    return status_;
  }

 private:
  pid_t pid_ = -1;
  std::optional<int> status_;
};

bool exited_with(std::optional<int> status, int code) {
  return status && WIFEXITED(*status) && WEXITSTATUS(*status) == code;
}

class EcuProcessTest : public testing::Test {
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
  Process safety{ZEROMETAL_SAFETY_ECU, interface()};
  const Process braking{ZEROMETAL_BRAKING_ECU, interface()};
  Process propulsion{ZEROMETAL_PROPULSION_ECU, interface()};
  ASSERT_TRUE(observe_until([&] {
    return in_state(EcuId::safety, EcuState::operational) &&
           in_state(EcuId::braking, EcuState::operational) &&
           in_state(EcuId::propulsion, EcuState::operational);
  }));
  ASSERT_EQ(request(), std::nullopt);

  braking.signal(SIGKILL);

  ASSERT_TRUE(observe_until([&] { return in_state(EcuId::propulsion, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}));

  safety.signal(SIGTERM);
  propulsion.signal(SIGINT);
  EXPECT_TRUE(exited_with(safety.wait(), 0));
  EXPECT_TRUE(exited_with(propulsion.wait(), 0));
}

TEST_F(EcuProcessTest, FailsOnMissingInterface) {
  Process braking{ZEROMETAL_BRAKING_ECU, "zm-missing"};

  EXPECT_TRUE(exited_with(braking.wait(), 1));
}

}  // namespace
