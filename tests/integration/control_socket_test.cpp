// Runs both ends of the control socket in this process; needs no CAN interface.

#include "control_socket.hpp"

#include <gtest/gtest.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <functional>
#include <future>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "zerometal/file_descriptor.hpp"

namespace {

using namespace std::chrono_literals;
using zerometal::FileDescriptor;
using zerometal::cli::ControlRequest;
using zerometal::cli::ControlServer;
using zerometal::cli::send_control_request;

/// The name of an interface that no other test run in progress uses.
std::string test_interface() { return "zt" + std::to_string(::getpid()); }

std::string socket_path() {
  return "/tmp/zerometal-" + std::to_string(::geteuid()) + "/" + test_interface() + ".sock";
}

/// Sends a request from another thread while `handle` answers it in this one. Returns the result, or the
/// error after "error: ".
std::string exchange(ControlServer& server, const std::string& request,
                     const std::function<void(const ControlRequest&)>& handle) {
  auto result = std::async(std::launch::async, [&]() -> std::string {
    try {
      return send_control_request(test_interface(), request);
    } catch (const std::runtime_error& error) {
      return std::string{"error: "} + error.what();
    }
  });
  while (result.wait_for(1ms) != std::future_status::ready) {
    for (const auto& received : server.poll()) {
      handle(received);
    }
  }
  return result.get();
}

/// Leaves a socket on which nobody listens, as a killed process does.
void leave_stale_socket() {
  const FileDescriptor socket{::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0)};
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  const auto path = socket_path();
  ASSERT_LT(path.size(), sizeof(address.sun_path));
  std::memcpy(&address.sun_path, path.c_str(), path.size());
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  ASSERT_EQ(::bind(socket.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)), 0);
}

TEST(ControlSocket, CarriesRequestsAndReplies) {
  ControlServer server{test_interface()};

  EXPECT_EQ(exchange(server, "first request",
                     [](const ControlRequest& request) { request.succeed("got " + request.text()); }),
            "got first request");
  EXPECT_EQ(exchange(server, "second", [](const ControlRequest& request) { request.fail("no"); }),
            "error: no");
  EXPECT_EQ(exchange(server, "third", [](const ControlRequest& request) { request.succeed(""); }), "");
}

TEST(ControlSocket, ReportsAnEndWithoutReply) {
  ControlServer server{test_interface()};
  EXPECT_EQ(exchange(server, "request", [](const ControlRequest&) {}), "error: boot ended without a reply");
}

TEST(ControlSocket, FailsWithoutServer) {
  EXPECT_THROW(static_cast<void>(send_control_request(test_interface(), "request")), std::runtime_error);
  { const ControlServer server{test_interface()}; }
  EXPECT_THROW(static_cast<void>(send_control_request(test_interface(), "request")), std::runtime_error);
  EXPECT_NE(::access(socket_path().c_str(), F_OK), 0);
}

TEST(ControlSocket, RejectsNamesThatAreNotInterfaces) {
  for (const std::string name : {"", "../other", "sixteen-letters-"}) {
    EXPECT_THROW(static_cast<void>(send_control_request(name, "request")), std::runtime_error) << name;
    EXPECT_THROW(ControlServer{name}, std::runtime_error) << name;
  }
}

TEST(ControlSocket, AllowsOneServerPerInterface) {
  ControlServer first{test_interface()};
  EXPECT_THROW(ControlServer{test_interface()}, std::runtime_error);

  // The attempt does not disturb the first one.
  EXPECT_EQ(exchange(first, "request", [](const ControlRequest& request) { request.succeed("first"); }),
            "first");
}

TEST(ControlSocket, ReplacesTheSocketOfAKilledServer) {
  { const ControlServer creates_directory{test_interface()}; }
  leave_stale_socket();
  EXPECT_THROW(static_cast<void>(send_control_request(test_interface(), "request")), std::runtime_error);

  ControlServer server{test_interface()};
  EXPECT_EQ(exchange(server, "request", [](const ControlRequest& request) { request.succeed("ok"); }), "ok");
}

TEST(ControlSocket, OnlyItsOwnerCanReachIt) {
  const ControlServer server{test_interface()};
  const auto path = socket_path();
  struct stat status {};
  ASSERT_EQ(::lstat(path.substr(0, path.rfind('/')).c_str(), &status), 0);
  EXPECT_EQ(status.st_uid, ::geteuid());
  EXPECT_EQ(status.st_mode & 0777U, 0700U);
}

}  // namespace
