// Runs ECUs that are connected to the bus by a gateway. Besides the bus, this needs two interfaces, named by
// ZEROMETAL_TEST_ECU_INTERFACES and separated by a comma.

#include <gtest/gtest.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include "can_bus_test.hpp"
#include "cli.hpp"
#include "zerometal/can_frame.hpp"
#include "zerometal/can_log.hpp"
#include "zerometal/child_process.hpp"
#include "zerometal/file_descriptor.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

constexpr ExitStatus success{.signaled = false, .value = cli::exit_success};
constexpr ExitStatus failure{.signaled = false, .value = cli::exit_failure};

CanFrame make_frame(std::uint32_t id) { return CanFrame::create(id, std::array{std::byte{7}}).value(); }

class GatewayTest : public zerometal::testing::CanBusTest {
 protected:
  void SetUp() override {
    CanBusTest::SetUp();
    if (IsSkipped()) {
      return;
    }
    const char* const names = std::getenv("ZEROMETAL_TEST_ECU_INTERFACES");  // NOLINT(concurrency-mt-unsafe)
    if (names == nullptr) {
      GTEST_SKIP() << "ZEROMETAL_TEST_ECU_INTERFACES is not set";
    }
    const std::string_view text{names};
    const auto comma = text.find(',');
    ASSERT_NE(comma, std::string_view::npos);
    first_ = text.substr(0, comma);
    second_ = text.substr(comma + 1);
    remove_files();
  }

  void TearDown() override { remove_files(); }

  /// Describes the vehicle, and the run if `more` starts with a comma.
  void write_config(const std::string& ecus, const std::string& more = "") const {
    std::ofstream{path()} << R"({"interface": ")" << interface() << R"(", "ecus": [)" << ecus << "]" << more
                          << "}";
  }

  /// A program for the shell, on the first interface.
  [[nodiscard]] std::string shell(const std::string& script) const {
    return R"({"name": "app", "interface": ")" + first_ + R"(", "command": ["/bin/sh", "-c", ")" + script +
           "\"]}";
  }

  /// An ECU that `boot` knows nothing about but its name, on the first interface.
  [[nodiscard]] std::string board() const {
    return R"({"name": "board", "interface": ")" + first_ + R"(", "external": true})";
  }

  /// Starts `boot` and waits until the gateway of the board forwards to the bus.
  [[nodiscard]] ChildProcess boot_with_board(SocketCanTransport& board_connection) {
    ChildProcess boot{ZEROMETAL_CLI, {"boot", path(), "--events", events_path()}};
    SocketCanTransport bus{interface()};
    EXPECT_TRUE(observe_until([&] {
      return std::filesystem::exists(events_path()) && board_connection.send(make_frame(0x7FF)) &&
             bus.receive().has_value();
    }));
    return boot;
  }

  /// The first event with a name, or null.
  [[nodiscard]] nlohmann::json event(const std::string& name) const {
    std::ifstream file{events_path()};
    for (std::string line; std::getline(file, line);) {
      auto parsed = nlohmann::json::parse(line);
      if (parsed.at("event") == name) {
        return parsed;
      }
    }
    return {};
  }

  /// Runs a command on the vehicle, within this process.
  [[nodiscard]] int control(std::vector<std::string_view> args, std::string& output) const {
    args.insert(args.end(), {"--interface", interface()});
    std::ostringstream text;
    const int status = cli::run(args, text, text);
    output = text.str();
    return status;
  }

  [[nodiscard]] std::string path() const {
    return ::testing::TempDir() + "zerometal_gateway_" + interface() + ".json";
  }
  [[nodiscard]] std::string events_path() const { return path() + "l"; }
  [[nodiscard]] const std::string& first() const { return first_; }
  [[nodiscard]] const std::string& second() const { return second_; }

  void remove_files() const {
    std::error_code ignored;
    std::filesystem::remove(path(), ignored);
    std::filesystem::remove(events_path(), ignored);
  }

 private:
  std::string first_;
  std::string second_;
};

/// ECUs that send heartbeats of ZeroMetal and would also run without a gateway, but get no help from `boot`.
class GatewayFaultTest : public GatewayTest, public ::testing::WithParamInterface<std::string> {
 protected:
  [[nodiscard]] static std::string braking(const std::string& interface) {
    return R"({"name": "brakes", "id": 22, "interface": ")" + interface + R"(", "command": [")" +
           ZEROMETAL_BRAKING_ECU + R"(", ")" + interface +
           R"(", "--id", "22", "--monitor", "20", "--heartbeat-timeout", "300ms"]})";
  }
};

TEST_P(GatewayFaultTest, IsNoticedByTheOthers) {
  const std::string propulsion = R"({"name": "motor", "id": 23, "interface": ")" + second() +
                                 R"(", "command": [")" + ZEROMETAL_PROPULSION_ECU + R"(", ")" + second() +
                                 R"(", "--id", "23", "--monitor", "20", "--heartbeat-timeout", "300ms"]})";
  write_config(
      R"({"name": "safety", "id": 20, "controller": "safety"}, )" + braking(first()) + ", " + propulsion,
      R"(, "timeouts": {"heartbeat": "300ms"}, "faults": [")" + GetParam() + R"("])");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path(), "--events", events_path()}};
  ASSERT_TRUE(observe_until([&] {
    return in_state(EcuId{20}, EcuState::operational) && in_state(EcuId{22}, EcuState::operational) &&
           in_state(EcuId{23}, EcuState::operational);
  }));
  ASSERT_EQ(request(), std::nullopt);

  // The safety ECU hears of it through one gateway, and the other program of its request through a second.
  EXPECT_TRUE(observe_until([&] { return in_state(EcuId{23}, EcuState::safe_state); }));
  EXPECT_EQ(request(), (SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId{22}}));
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
  EXPECT_EQ(event("fault_injected").at("ecu"), "brakes");
  EXPECT_EQ(event("state_entered").is_null(), false);
}

INSTANTIATE_TEST_SUITE_P(Gateway, GatewayFaultTest,
                         ::testing::Values("crash:brakes@1s", "mute:brakes@1s", "drop:brakes@1s=100%",
                                           "malform:brakes@1s=100%", "delay:brakes@1s=800ms"),
                         [](const auto& test) { return test.param.substr(0, test.param.find(':')); });

TEST_F(GatewayTest, ForwardsEveryIdentifierInBothDirections) {
  write_config(board());
  SocketCanTransport board_connection{first()};
  auto boot = boot_with_board(board_connection);
  SocketCanTransport bus{interface()};

  for (const auto id : {0x000U, 0x010U, 0x101U, 0x700U, CanFrame::max_id}) {
    std::optional<CanFrame> received;
    ASSERT_TRUE(board_connection.send(make_frame(id)));
    EXPECT_TRUE(observe_until([&] { return (received = bus.receive()) == make_frame(id); })) << id;
    ASSERT_TRUE(bus.send(make_frame(id)));
    EXPECT_TRUE(observe_until([&] { return (received = board_connection.receive()) == make_frame(id); }))
        << id;
  }

  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
  // They look like a heartbeat or a request, but this vehicle has nobody who sends those.
  EXPECT_TRUE(event("state_entered").is_null());
  EXPECT_TRUE(event("safe_state_requested").is_null());
  const auto frames = event("frames_forwarded");
  EXPECT_GE(frames.at("from_ecu"), 6);
  EXPECT_EQ(frames.at("to_ecu"), 5);
  EXPECT_EQ(frames.at("lost"), 0);
}

TEST_F(GatewayTest, KeepsTheOrderOfABurst) {
  write_config(board());
  SocketCanTransport board_connection{first()};
  auto boot = boot_with_board(board_connection);
  SocketCanTransport bus{interface()};
  constexpr std::uint32_t count = 200;
  for (std::uint32_t id = 0; id < count; ++id) {
    ASSERT_TRUE(board_connection.send(make_frame(id)));
  }
  std::uint32_t next = 0;
  EXPECT_TRUE(observe_until([&] {
    while (const auto frame = bus.receive()) {
      // Frames that were sent while waiting for the gateway can still arrive.
      if (frame->id() != CanFrame::max_id) {
        EXPECT_EQ(frame->id(), next++);
      }
    }
    return next == count;
  })) << next;
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(GatewayTest, InjectsFaultsIntoABoardWhileItRuns) {
  write_config(board());
  SocketCanTransport board_connection{first()};
  auto boot = boot_with_board(board_connection);

  std::string output;
  EXPECT_EQ(control({"fault", "board", "crash"}, output), cli::exit_failure);
  EXPECT_EQ(output, "zerometal: board is external, so it cannot be crashed\n");
  EXPECT_EQ(control({"fault", "board", "mute"}, output), cli::exit_success) << output;
  EXPECT_TRUE(observe_until([&] { return !event("fault_injected").is_null(); }));
  EXPECT_EQ(control({"inspect", "board"}, output), cli::exit_success);
  EXPECT_NE(output.find("Interface:         " + first()), std::string::npos) << output;
  EXPECT_NE(output.find("mute"), std::string::npos) << output;

  // Identifiers from 0x700 on are not spared.
  SocketCanTransport bus{interface()};
  ASSERT_TRUE(board_connection.send(make_frame(0x702)));
  observe_until([] { return false; }, 100ms);
  EXPECT_EQ(bus.receive(), std::nullopt);

  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), success);
}

TEST_F(GatewayTest, FreezesAllButTheHeartbeatsInTheOrderOfTheTimes) {
  const auto gateway = std::filesystem::path{ZEROMETAL_CLI}.replace_filename("zerometal-gateway");
  // If the mute were waited for first, because it is given first, nothing would be frozen yet.
  ChildProcess process{
      gateway, {first(), interface(), "--id", "22", "--fault", "mute@1000s", "--fault", "freeze@1ms"}};
  SocketCanTransport ecu{first()};
  SocketCanTransport bus{interface()};
  ASSERT_TRUE(observe_until([&] { return ecu.send(make_frame(0x7FF)) && bus.receive().has_value(); }));
  observe_until([] { return false; }, 50ms);

  const auto arrives_as = [&](const CanFrame& sent, const CanFrame& expected) {
    std::optional<CanFrame> received;
    return ecu.send(sent) && observe_until([&] {
             while ((received = bus.receive()) && received->id() != sent.id()) {
             }
             return received.has_value();
           }) &&
           received == expected;
  };
  const auto heartbeat = [](std::uint8_t sequence) {
    return encode(Heartbeat{.sender = EcuId{22}, .state = EcuState::operational, .sequence = sequence});
  };
  const auto other = CanFrame::create(0x300, std::array{std::byte{8}}).value();
  EXPECT_TRUE(arrives_as(make_frame(0x300), make_frame(0x300)));
  EXPECT_TRUE(arrives_as(other, make_frame(0x300)));
  EXPECT_TRUE(arrives_as(heartbeat(1), heartbeat(1)));
  EXPECT_TRUE(arrives_as(heartbeat(2), heartbeat(2)));

  process.signal(SIGTERM);
  EXPECT_EQ(wait_for_exit(process), success);
}

TEST_F(GatewayTest, FramesThatAreNotSupportedMakeTheRunFail) {
  write_config(board());
  SocketCanTransport board_connection{first()};
  auto boot = boot_with_board(board_connection);

  const FileDescriptor socket{::socket(PF_CAN, SOCK_RAW | SOCK_CLOEXEC, CAN_RAW)};
  sockaddr_can address{};
  address.can_family = AF_CAN;
  address.can_ifindex = static_cast<int>(::if_nametoindex(first().c_str()));
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): as the sockets API requires.
  ASSERT_EQ(::bind(socket.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)), 0);
  can_frame extended{};
  extended.can_id = 0x18FEF100U | CAN_EFF_FLAG;
  ASSERT_EQ(::send(socket.get(), &extended, sizeof(extended), 0), static_cast<ssize_t>(sizeof(extended)));

  observe_until([] { return false; }, 50ms);
  boot.signal(SIGINT);
  EXPECT_EQ(wait_for_exit(boot), failure);
  EXPECT_EQ(event("frames_forwarded").at("unsupported"), 1);
  EXPECT_EQ(event("run_ended").at("clean"), false);
}

TEST_F(GatewayTest, AProgramThatNeverSendsMakesTheRunFail) {
  write_config(shell("sleep 30 & wait"), R"(, "duration": "300ms")");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path(), "--events", events_path()}};
  EXPECT_EQ(wait_for_exit(boot), failure);
  EXPECT_EQ(event("frames_forwarded").at("from_ecu"), 0);
}

TEST_F(GatewayTest, AProgramHasNothingToRead) {
  // `read` fails at once at the end of the input. On the socket of the SDK it would wait.
  write_config(shell("read line; exit 5"), R"(, "duration": "4s")");
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path(), "--events", events_path()}};
  EXPECT_EQ(wait_for_exit(boot), failure);
  EXPECT_EQ(event("ecu_ended").value("status", -1), 5);
}

TEST_F(GatewayTest, FramesAreSentInTheOrderOfTheirTimes) {
  write_config(board(), R"(, "send": ["603#03@300ms", "601#01@200ms", "602#02@200ms"], "duration": "1s")");
  SocketCanTransport board_connection{first()};
  ChildProcess boot{ZEROMETAL_CLI, {"boot", path(), "--send", "604#@400ms", "--events", events_path()}};
  std::vector<std::string> received;
  EXPECT_TRUE(observe_until([&] {
    while (const auto frame = board_connection.receive()) {
      received.push_back(format_frame(*frame));
    }
    return received.size() == 4;
  }));
  EXPECT_EQ(received, (std::vector<std::string>{"601#01", "602#02", "603#03", "604#"}));
  EXPECT_EQ(wait_for_exit(boot), success);
  EXPECT_EQ(event("frame_sent").at("frame"), "601#01");
}

/// Runs with checks of frames, on a board that falls silent.
class FrameCheckTest : public GatewayTest {
 protected:
  std::optional<ExitStatus> run(const std::string& checks, const std::vector<CanFrame>& before,
                                const std::vector<CanFrame>& after) {
    return repeat_if_inconclusive([&] { return run_once(checks, before, after, false); });
  }

  /// Starts `boot` with the checks, and lets it pause if `stall`. Returns how it ends if the board sends
  /// these frames, each on the bus, as an ECU that watches the board would.
  std::optional<ExitStatus> run_once(const std::string& checks, const std::vector<CanFrame>& before,
                                     const std::vector<CanFrame>& after, bool stall) {
    remove_files();
    write_config(board(), R"(, "checks": [)" + checks + "]");
    SocketCanTransport board_connection{first()};
    auto boot = boot_with_board(board_connection);
    SocketCanTransport bus{interface()};
    send_all(bus, before);
    std::string output;
    EXPECT_EQ(control({"fault", "board", "mute"}, output), cli::exit_success) << output;
    EXPECT_TRUE(observe_until([&] { return !event("fault_injected").is_null(); }));
    send_all(bus, after);
    if (stall) {
      boot.signal(SIGSTOP);
      observe_until([] { return false; }, 200ms);
      boot.signal(SIGCONT);
      EXPECT_TRUE(observe_until([&] { return !event("machine_stalled").is_null(); }));
    }
    observe_until([] { return false; }, 50ms);
    boot.signal(SIGINT);
    return wait_for_exit(boot);
  }

 private:
  void send_all(SocketCanTransport& bus, const std::vector<CanFrame>& frames) {
    for (const auto& frame : frames) {
      EXPECT_TRUE(bus.send(frame));
    }
    observe_until([] { return false; }, 50ms);
  }
};

TEST_F(FrameCheckTest, DecideTheExitStatus) {
  const auto emergency = parse_frame("081#3081111B").value();
  const auto other = parse_frame("081#0050").value();
  const std::string within = R"("frame-within=081#3081@1s")";
  EXPECT_EQ(run(within, {other}, {emergency}), success);
  EXPECT_EQ(event("frame_matched").at("frame"), "081#3081111B");
  EXPECT_EQ(event("check_evaluated").at("passed"), true);
  EXPECT_EQ(run(within, {other}, {other}), failure);
  EXPECT_EQ(event("check_evaluated").at("detail"), "no such frame appeared");
  EXPECT_EQ(run(within, {emergency}, {emergency}), failure);

  EXPECT_EQ(run(R"("no-frame=081#3081")", {other}, {other}), success);
  EXPECT_EQ(run(R"("no-frame=082", "no-frame=081#3081")", {}, {emergency}), failure);
}

TEST_F(FrameCheckTest, AStallExcusesOnlyWhatFailed) {
  const auto emergency = parse_frame("081#3081").value();
  EXPECT_EQ(run_once(R"("no-frame=081")", {}, {emergency}, true), inconclusive);
  EXPECT_EQ(event("check_evaluated").at("inconclusive"), true);
  const auto late = [&] { return run_once(R"("frame-within=081@1s")", {}, {emergency}, true); };
  EXPECT_EQ(repeat_if_inconclusive(late), success);
}

TEST_F(GatewayTest, LosingTheGatewayMakesTheRunFail) {
  write_config(board());
  const std::string script =
      "\"$0\" boot \"$1\" --events \"$2\" & boot=$!; "
      "trap 'pkill -KILL -P $boot -f zerometal-gateway; sleep 0.3; kill $boot' USR1; "
      "while kill -0 $boot 2>/dev/null; do wait $boot; status=$?; done; exit $status";
  ChildProcess shell{"/bin/sh", {"-c", script, ZEROMETAL_CLI, path(), events_path()}};
  SocketCanTransport board_connection{first()};
  SocketCanTransport bus{interface()};
  ASSERT_TRUE(
      observe_until([&] { return board_connection.send(make_frame(0x7FF)) && bus.receive().has_value(); }));
  shell.signal(SIGUSR1);
  EXPECT_EQ(wait_for_exit(shell), failure);
}

TEST_F(GatewayTest, RefusesAnInterfaceThatIsInUseOrMissing) {
  write_config(shell("sleep 30 & wait"));
  SocketCanTransport other{first()};
  ChildProcess in_use{ZEROMETAL_CLI, {"boot", path(), "--duration", "1s"}};
  EXPECT_TRUE(observe_until([&] { return !other.send(make_frame(1)) || in_use.poll().has_value(); }));
  EXPECT_EQ(in_use.poll(), failure);

  write_config(R"({"name": "app", "interface": "zm-missing", "command": ["/bin/true"]})");
  ChildProcess missing{ZEROMETAL_CLI, {"boot", path()}};
  EXPECT_EQ(wait_for_exit(missing), failure);
}

}  // namespace
