#include "zerometal/socketcan_transport.hpp"

#include <gtest/gtest.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <thread>

#include "zerometal/can_frame.hpp"
#include "zerometal/file_descriptor.hpp"
#include "zerometal/log_time.hpp"

namespace {

using namespace std::chrono_literals;
using zerometal::CanFrame;
using zerometal::FileDescriptor;
using zerometal::SocketCanTransport;

CanFrame make_frame(std::uint32_t id, std::span<const std::byte> data = {}) {
  return CanFrame::create(id, data).value();
}

/// Waits up to one second for a frame, since the kernel may deliver it asynchronously.
std::optional<CanFrame> wait_for_frame(SocketCanTransport& transport) {
  const auto deadline = std::chrono::steady_clock::now() + 1s;
  auto frame = transport.receive();
  while (!frame && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(1ms);
    frame = transport.receive();
  }
  return frame;
}

std::error_code connect_error(const std::string& interface) {
  try {
    const SocketCanTransport transport{interface};
  } catch (const std::system_error& error) {
    return error.code();
  }
  return {};
}

/// Runs against the interface named by ZEROMETAL_TEST_CAN_INTERFACE; skipped if it is not set.
class SocketCanTransportTest : public testing::Test {
 protected:
  void SetUp() override {
    // Nothing modifies the environment while tests run.
    const char* const name = std::getenv("ZEROMETAL_TEST_CAN_INTERFACE");  // NOLINT(concurrency-mt-unsafe)
    if (name == nullptr) {
      GTEST_SKIP() << "ZEROMETAL_TEST_CAN_INTERFACE is not set";
    }
    interface_ = name;
  }

  [[nodiscard]] const std::string& interface() const { return interface_; }

 private:
  std::string interface_;
};

TEST_F(SocketCanTransportTest, RejectsMissingInterface) {
  EXPECT_EQ(connect_error("zm-missing"), std::errc::no_such_device);
}

TEST_F(SocketCanTransportTest, RejectsInterfaceThatIsNotCan) {
  EXPECT_EQ(connect_error("lo"), std::errc::no_such_device);
}

TEST_F(SocketCanTransportTest, ReceiveReturnsNothingWhenIdle) {
  SocketCanTransport transport{interface()};

  EXPECT_EQ(transport.receive(), std::nullopt);
  EXPECT_EQ(transport.dropped_count(), 0U);
}

TEST_F(SocketCanTransportTest, PreservesIdAndData) {
  SocketCanTransport sender{interface()};
  SocketCanTransport receiver{interface()};
  constexpr std::array data{std::byte{1}, std::byte{2}, std::byte{3},    std::byte{4},
                            std::byte{5}, std::byte{6}, std::byte{0xFF}, std::byte{0}};

  for (const auto size : {std::size_t{0}, std::size_t{3}, data.size()}) {
    const auto frame = make_frame(CanFrame::max_id, std::span{data}.first(size));
    ASSERT_TRUE(sender.send(frame));
    EXPECT_EQ(wait_for_frame(receiver), frame);
  }
}

TEST_F(SocketCanTransportTest, BroadcastsToPeersButNotTheSender) {
  SocketCanTransport sender{interface()};
  SocketCanTransport first{interface()};
  SocketCanTransport second{interface()};

  ASSERT_TRUE(sender.send(make_frame(1)));
  EXPECT_EQ(wait_for_frame(first), make_frame(1));
  EXPECT_EQ(wait_for_frame(second), make_frame(1));

  // An echo of frame 1 would arrive at the sender before this reply.
  ASSERT_TRUE(first.send(make_frame(2)));
  EXPECT_EQ(wait_for_frame(sender), make_frame(2));
}

TEST_F(SocketCanTransportTest, DeliversInSendOrder) {
  SocketCanTransport sender{interface()};
  SocketCanTransport receiver{interface()};

  for (const std::uint32_t id : {3U, 1U, 2U}) {
    ASSERT_TRUE(sender.send(make_frame(id)));
  }

  EXPECT_EQ(wait_for_frame(receiver), make_frame(3));
  EXPECT_EQ(wait_for_frame(receiver), make_frame(1));
  EXPECT_EQ(wait_for_frame(receiver), make_frame(2));
}

TEST_F(SocketCanTransportTest, IgnoresOrCountsExtendedAndRemoteFrames) {
  SocketCanTransport receiver{interface()};
  SocketCanTransport counter{interface(), SocketCanTransport::Timestamps::off,
                             SocketCanTransport::UnsupportedFrames::count};
  SocketCanTransport timed_counter{interface(), SocketCanTransport::Timestamps::on,
                                   SocketCanTransport::UnsupportedFrames::count};
  const FileDescriptor raw_socket{::socket(PF_CAN, SOCK_RAW | SOCK_CLOEXEC, CAN_RAW)};
  ASSERT_GE(raw_socket.get(), 0);
  sockaddr_can address{};
  address.can_family = AF_CAN;
  address.can_ifindex = static_cast<int>(::if_nametoindex(interface().c_str()));
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): required by the sockets API.
  ASSERT_EQ(::bind(raw_socket.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)), 0);

  for (const canid_t id : {0x5U | CAN_EFF_FLAG, 0x6U | CAN_RTR_FLAG, 0x7U}) {
    can_frame frame{};
    frame.can_id = id;
    ASSERT_EQ(::send(raw_socket.get(), &frame, sizeof(frame), 0), static_cast<ssize_t>(sizeof(frame)));
  }

  EXPECT_EQ(wait_for_frame(receiver), make_frame(7));
  EXPECT_EQ(receiver.unsupported_count(), 0);
  EXPECT_EQ(wait_for_frame(counter), make_frame(7));
  EXPECT_EQ(counter.unsupported_count(), 2);
  const auto timed = timed_counter.receive_with_time();
  ASSERT_TRUE(timed);
  EXPECT_EQ(timed->frame, make_frame(7));
  EXPECT_EQ(timed_counter.unsupported_count(), 2);
}

TEST_F(SocketCanTransportTest, ReportsWhenAFrameArrivedNotWhenItWasRead) {
  SocketCanTransport sender{interface()};
  SocketCanTransport receiver{interface(), SocketCanTransport::Timestamps::on};
  EXPECT_EQ(receiver.receive_with_time(), std::nullopt);

  const auto before = zerometal::log_time_now();
  ASSERT_TRUE(sender.send(make_frame(0x123)));
  const auto after = zerometal::log_time_now();
  std::this_thread::sleep_for(50ms);

  const auto entry = receiver.receive_with_time();
  ASSERT_TRUE(entry.has_value());
  EXPECT_EQ(entry->frame, make_frame(0x123));
  EXPECT_GE(entry->time, before);
  // On vcan a frame normally arrives while it is being sent, but may have to wait for a moment.
  EXPECT_LE(entry->time, after + 40ms);
}

TEST_F(SocketCanTransportTest, CountsEveryFrameDroppedByFullQueue) {
  SocketCanTransport sender{interface()};
  SocketCanTransport receiver{interface()};

  // Bounded so that a broken counter fails the test instead of hanging it.
  constexpr std::uint64_t send_limit = 100'000;
  std::uint64_t sent = 0;
  while (receiver.dropped_count() < 10 && sent < send_limit) {
    ASSERT_TRUE(sender.send(make_frame(static_cast<std::uint32_t>(sent % CanFrame::max_id))));
    ++sent;
  }
  ASSERT_GE(receiver.dropped_count(), 10U);

  // The oldest frames are kept, in order, and every other frame is accounted for.
  std::uint64_t received = 0;
  while (const auto frame = receiver.receive()) {
    ASSERT_EQ(frame->id(), received % CanFrame::max_id);
    ++received;
  }
  EXPECT_EQ(received + receiver.dropped_count(), sent);
  EXPECT_EQ(sender.dropped_count(), 0U);
}

}  // namespace
