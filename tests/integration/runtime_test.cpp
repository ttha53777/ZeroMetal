// Runs the runtime with ordinary system programs in place of ECUs; needs no CAN interface.

#include "zerometal/runtime.hpp"

#include <gtest/gtest.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "describe_exits.hpp"
#include "zerometal/file_descriptor.hpp"

namespace {

using namespace std::chrono_literals;
using zerometal::EcuExit;
using zerometal::EcuProcessSpec;
using zerometal::FileDescriptor;
using zerometal::Runtime;
using zerometal::testing::describe;
using Exits = std::map<std::string, std::string>;

EcuProcessSpec shell(std::string name, std::string script) {
  return {.name = std::move(name), .executable = "/bin/sh", .arguments = {"-c", std::move(script)}};
}

EcuProcessSpec sleeper(std::string name) {
  return {.name = std::move(name), .executable = "/bin/sleep", .arguments = {"60"}};
}

/// Polls until an ECU ends, for at most five seconds.
std::vector<EcuExit> wait_for_exit(Runtime& runtime) {
  const auto deadline = std::chrono::steady_clock::now() + 5s;
  auto exits = runtime.poll();
  while (exits.empty() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(1ms);
    exits = runtime.poll();
  }
  return exits;
}

/// True if this process has no children, running or waiting to be reaped.
bool has_no_children() { return ::waitpid(-1, nullptr, WNOHANG) == -1 && errno == ECHILD; }

TEST(Runtime, ReportsEachExitOnce) {
  Runtime runtime{{sleeper("running"), shell("exiting", "exit 3")}};

  EXPECT_EQ(describe(wait_for_exit(runtime)), (Exits{{"exiting", "exit 3"}}));
  EXPECT_TRUE(runtime.poll().empty());
}

TEST(Runtime, ExchangesMessagesWithAnEcu) {
  // This ECU sends back what it receives, and ends when that is not possible.
  Runtime runtime{
      {{.name = "echo", .executable = "/bin/sh", .arguments = {"-c", "exec /bin/cat >&0"}}, sleeper("deaf")}};
  EXPECT_EQ(runtime.receive("echo"), std::nullopt);
  ASSERT_TRUE(runtime.send("echo", "hello"));

  std::optional<std::string> message;
  const auto deadline = std::chrono::steady_clock::now() + 5s;
  while (!(message = runtime.receive("echo")) && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(1ms);
  }
  EXPECT_EQ(message, "hello");

  // One that does not read its messages cannot block the runtime.
  int accepted = 0;
  while (runtime.send("deaf", "hello")) {
    ASSERT_LT(++accepted, 100'000);
  }
  EXPECT_GT(accepted, 0);

  runtime.signal("echo", SIGKILL);
  EXPECT_EQ(describe(wait_for_exit(runtime)), (Exits{{"echo", "signal 9"}}));
  EXPECT_FALSE(runtime.send("echo", "hello"));
  EXPECT_EQ(runtime.receive("echo"), std::nullopt);
  EXPECT_THROW(static_cast<void>(runtime.send("missing", "hello")), std::invalid_argument);
}

TEST(Runtime, SignalsOnlyTheNamedEcu) {
  Runtime runtime{{sleeper("first"), sleeper("second")}};

  runtime.signal("second", SIGKILL);

  EXPECT_EQ(describe(wait_for_exit(runtime)), (Exits{{"second", "signal 9"}}));
  EXPECT_NO_THROW(runtime.signal("second", SIGKILL));
  EXPECT_THROW(runtime.signal("third", SIGKILL), std::invalid_argument);
}

TEST(Runtime, ShutdownKillsOnlyEcusThatDoNotStop) {
  Runtime runtime{{sleeper("willing"), sleeper("stuck")}};
  // A stopped process cannot act on SIGTERM. Wait for the stop to take effect, since of two pending
  // signals the kernel may deliver SIGTERM first.
  runtime.signal("stuck", SIGSTOP);
  siginfo_t info{};
  ASSERT_EQ(::waitid(P_ALL, 0, &info, WSTOPPED), 0);

  const auto exits = runtime.shutdown(200ms);

  EXPECT_EQ(describe(exits), (Exits{{"willing", "signal 15"}, {"stuck", "signal 9"}}));
  EXPECT_TRUE(has_no_children());
}

TEST(Runtime, ShutdownDoesNotWaitForGracePeriodUnnecessarily) {
  Runtime runtime{{sleeper("willing")}};

  const auto start = std::chrono::steady_clock::now();
  EXPECT_EQ(runtime.shutdown(60s).size(), 1U);
  EXPECT_LT(std::chrono::steady_clock::now() - start, 10s);
  EXPECT_TRUE(runtime.shutdown(60s).empty());
}

TEST(Runtime, DestructionLeavesNoChildren) {
  { const Runtime runtime{{sleeper("first"), sleeper("second")}}; }

  EXPECT_TRUE(has_no_children());
}

TEST(Runtime, FailedStartReportsReasonAndLeavesNoChildren) {
  std::error_code code;
  try {
    const Runtime runtime{{sleeper("first"), {.name = "bad", .executable = "/nonexistent", .arguments = {}}}};
  } catch (const std::system_error& error) {
    code = error.code();
  }

  EXPECT_EQ(code, std::errc::no_such_file_or_directory);
  EXPECT_TRUE(has_no_children());
}

TEST(Runtime, RejectsDuplicateNames) {
  EXPECT_THROW((Runtime{{sleeper("same"), sleeper("same")}}), std::invalid_argument);
  EXPECT_TRUE(has_no_children());
}

TEST(Runtime, EcusDoNotOutliveKilledRuntime) {
  std::array<int, 2> ends{};
  ASSERT_EQ(::pipe(ends.data()), 0);
  const FileDescriptor reader{ends[0]};
  std::optional<FileDescriptor> writer{std::in_place, ends[1]};

  const pid_t supervisor = ::fork();
  ASSERT_GE(supervisor, 0);
  if (supervisor == 0) {
    // The ECU inherits the pipe, announces itself on it, and holds it open for as long as it lives.
    const Runtime runtime{{shell("ecu", "echo >&" + std::to_string(ends[1]) + "; exec sleep 60")}};
    ::pause();
    ::_exit(0);
  }
  writer.reset();

  const auto read_within_5s = [&] {
    pollfd event{.fd = reader.get(), .events = POLLIN, .revents = 0};
    char byte = 0;
    return ::poll(&event, 1, 5000) == 1 ? ::read(reader.get(), &byte, 1) : -1;
  };
  EXPECT_EQ(read_within_5s(), 1);

  ::kill(supervisor, SIGKILL);
  ::waitpid(supervisor, nullptr, 0);

  // End of file: no process holds the pipe any more.
  EXPECT_EQ(read_within_5s(), 0);
}

}  // namespace
