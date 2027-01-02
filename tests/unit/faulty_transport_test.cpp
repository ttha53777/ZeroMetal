#include "zerometal/faulty_transport.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

#include "zerometal/can_frame.hpp"
#include "zerometal/in_memory_transport.hpp"

namespace {

using namespace std::chrono_literals;
using zerometal::CanFrame;
using zerometal::FaultKind;
using zerometal::FaultyTransport;
using zerometal::InMemoryBus;
using zerometal::InMemoryTransport;
using zerometal::TimePoint;
using zerometal::Transport;

CanFrame frame_with_id(std::uint32_t id) {
  return CanFrame::create(id, std::array{std::byte{1}, std::byte{2}}).value();
}

class FaultyTransportTest : public ::testing::Test {
 protected:
  /// Sends frames with identifiers from zero and returns those that arrive.
  std::vector<CanFrame> send_through(FaultyTransport& transport, std::uint32_t count) {
    std::vector<CanFrame> arrived;
    for (std::uint32_t id = 0; id < count; ++id) {
      EXPECT_TRUE(transport.send(frame_with_id(id)));
      if (const auto frame = peer_.receive()) {
        arrived.push_back(*frame);
      }
    }
    return arrived;
  }

  InMemoryTransport& peer() { return peer_; }
  FaultyTransport& transport() { return transport_; }
  FaultyTransport make_transport(std::uint32_t seed,
                                 std::optional<std::uint32_t> never_frozen_id = std::nullopt) {
    return FaultyTransport{inner_, seed, never_frozen_id};
  }

 private:
  InMemoryBus bus_;
  InMemoryTransport peer_{bus_, 2000};
  InMemoryTransport inner_{bus_, 1};
  FaultyTransport transport_{inner_, 1};
};

TEST_F(FaultyTransportTest, PassesFramesThroughWithoutFaults) {
  EXPECT_TRUE(transport().send(frame_with_id(1)));
  EXPECT_EQ(peer().receive(), frame_with_id(1));
  EXPECT_EQ(transport().next_release(), std::nullopt);
}

TEST_F(FaultyTransportTest, MuteDiscardsOnlyOutgoingFrames) {
  transport().inject({.kind = FaultKind::mute, .time = {}});

  EXPECT_TRUE(send_through(transport(), 100).empty());

  EXPECT_TRUE(peer().send(frame_with_id(1)));
  EXPECT_TRUE(peer().send(frame_with_id(2)));
  EXPECT_EQ(transport().receive(), frame_with_id(1));
  EXPECT_EQ(transport().dropped_count(), 1U);
}

TEST_F(FaultyTransportTest, DropsTheGivenShareOfFrames) {
  transport().inject({.kind = FaultKind::drop, .time = {}, .percent = 30});

  const auto arrived = send_through(transport(), 2000).size();

  // The seed is fixed, so this cannot fail by chance.
  EXPECT_GT(arrived, 1300U);
  EXPECT_LT(arrived, 1500U);
}

TEST_F(FaultyTransportTest, LaterDropReplacesEarlierOne) {
  transport().inject({.kind = FaultKind::drop, .time = {}, .percent = 100});
  transport().inject({.kind = FaultKind::drop, .time = {}, .percent = 1});

  EXPECT_GT(send_through(transport(), 100).size(), 90U);
}

TEST_F(FaultyTransportTest, SeedDeterminesWhichFramesAreDropped) {
  const auto run_with_seed = [&](std::uint32_t seed) {
    auto transport = make_transport(seed);
    transport.inject({.kind = FaultKind::drop, .time = {}, .percent = 50});
    return send_through(transport, 100);
  };

  EXPECT_EQ(run_with_seed(1), run_with_seed(1));
  EXPECT_NE(run_with_seed(1), run_with_seed(2));
}

TEST_F(FaultyTransportTest, DropAfterMuteDoesNotUnmute) {
  transport().inject({.kind = FaultKind::mute, .time = {}});
  transport().inject({.kind = FaultKind::drop, .time = {}, .percent = 1});

  EXPECT_TRUE(send_through(transport(), 100).empty());
}

TEST_F(FaultyTransportTest, MalformedFramesLoseTheirLastByte) {
  transport().inject({.kind = FaultKind::malform, .time = {}, .percent = 100});

  EXPECT_TRUE(transport().send(frame_with_id(1)));
  EXPECT_EQ(peer().receive(), CanFrame::create(1, std::array{std::byte{1}}));

  const auto empty = CanFrame::create(1, {}).value();
  EXPECT_TRUE(transport().send(empty));
  EXPECT_EQ(peer().receive(), empty);
}

TEST_F(FaultyTransportTest, DelayedFramesArriveInOrderWhenDue) {
  transport().inject({.kind = FaultKind::delay, .time = {}, .delay = 50ms});
  EXPECT_TRUE(transport().advance(TimePoint{10ms}));
  EXPECT_TRUE(transport().send(frame_with_id(1)));
  EXPECT_TRUE(transport().send(frame_with_id(2)));
  EXPECT_TRUE(transport().advance(TimePoint{20ms}));
  EXPECT_TRUE(transport().send(frame_with_id(3)));
  EXPECT_EQ(transport().next_release(), TimePoint{60ms});

  EXPECT_TRUE(transport().advance(TimePoint{60ms - 1ns}));
  EXPECT_EQ(peer().receive(), std::nullopt);

  EXPECT_TRUE(transport().advance(TimePoint{60ms}));
  EXPECT_EQ(peer().receive(), frame_with_id(1));
  EXPECT_EQ(peer().receive(), frame_with_id(2));
  EXPECT_EQ(peer().receive(), std::nullopt);
  EXPECT_EQ(transport().next_release(), TimePoint{70ms});

  EXPECT_TRUE(transport().advance(TimePoint{1s}));
  EXPECT_EQ(peer().receive(), frame_with_id(3));
  EXPECT_EQ(transport().next_release(), std::nullopt);
}

TEST_F(FaultyTransportTest, ReportsCongestionWhenTooManyFramesAreDelayed) {
  transport().inject({.kind = FaultKind::delay, .time = {}, .delay = 1s});
  for (std::size_t i = 0; i < FaultyTransport::max_delayed_frames; ++i) {
    ASSERT_TRUE(transport().send(frame_with_id(1)));
  }
  EXPECT_FALSE(transport().send(frame_with_id(2)));

  EXPECT_TRUE(transport().advance(TimePoint{1s}));
  EXPECT_TRUE(transport().send(frame_with_id(2)));
}

TEST_F(FaultyTransportTest, FrozenFramesRepeatTheirFirstData) {
  const auto frame = [](std::uint32_t id, int data) {
    return CanFrame::create(id, std::array{static_cast<std::byte>(data)}).value();
  };
  constexpr std::uint32_t heartbeat_id = 3;
  auto transport = make_transport(1, heartbeat_id);
  ASSERT_TRUE(transport.send(frame(1, 0)));
  EXPECT_EQ(peer().receive(), frame(1, 0));

  transport.inject({.kind = FaultKind::freeze, .time = {}});
  for (const int data : {5, 6, 7}) {
    ASSERT_TRUE(transport.send(frame(1, data)));
    EXPECT_EQ(peer().receive(), frame(1, 5));
    ASSERT_TRUE(transport.send(frame(2, data + 10)));
    EXPECT_EQ(peer().receive(), frame(2, 15));
    ASSERT_TRUE(transport.send(frame(heartbeat_id, data)));
    EXPECT_EQ(peer().receive(), frame(heartbeat_id, data));
  }
}

TEST_F(FaultyTransportTest, RejectsFaultsOfTheProcess) {
  EXPECT_THROW(transport().inject({.kind = FaultKind::crash, .time = {}}), std::invalid_argument);
  EXPECT_THROW(transport().inject({.kind = FaultKind::overrun, .time = {}, .delay = 1ms}),
               std::invalid_argument);
}

/// Accepts a limited number of frames.
class CongestedTransport final : public Transport {
 public:
  void accept(int frames) { accepted_ += frames; }
  [[nodiscard]] bool send(const CanFrame& /*frame*/) override {
    if (accepted_ == 0) {
      return false;
    }
    --accepted_;
    return true;
  }
  [[nodiscard]] std::optional<CanFrame> receive() override { return std::nullopt; }
  [[nodiscard]] std::uint64_t dropped_count() const noexcept override { return 0; }

 private:
  int accepted_ = 0;
};

TEST(FaultyTransport, KeepsDelayedFramesThatTheNetworkRefuses) {
  CongestedTransport network;
  FaultyTransport transport{network, 1};
  transport.inject({.kind = FaultKind::delay, .time = {}, .delay = 10ms});
  EXPECT_TRUE(transport.send(frame_with_id(1)));
  EXPECT_TRUE(transport.send(frame_with_id(2)));

  network.accept(1);
  EXPECT_FALSE(transport.advance(TimePoint{10ms}));
  EXPECT_EQ(transport.next_release(), TimePoint{10ms});

  network.accept(1);
  EXPECT_TRUE(transport.advance(TimePoint{20ms}));
  EXPECT_EQ(transport.next_release(), std::nullopt);
}

TEST(FaultyTransport, DoesNotAffectPhysicalSignals) {
  InMemoryBus bus;
  InMemoryTransport peer{bus, 4};
  InMemoryTransport inner{bus, 4};
  FaultyTransport transport{inner, 1};
  for (const auto& fault : {zerometal::Fault{.kind = FaultKind::mute, .time = {}},
                            zerometal::Fault{.kind = FaultKind::freeze, .time = {}},
                            zerometal::Fault{.kind = FaultKind::malform, .time = {}, .percent = 100},
                            zerometal::Fault{.kind = FaultKind::delay, .time = {}, .delay = 1s}}) {
    transport.inject(fault);
  }
  for (const auto value : {std::byte{1}, std::byte{2}}) {
    const auto frame = CanFrame::create(0x700, std::array{value}).value();
    EXPECT_TRUE(transport.send(frame));
    EXPECT_EQ(peer.receive(), frame);
  }
  EXPECT_TRUE(transport.send(frame_with_id(0x6FF)));
  EXPECT_EQ(peer.receive(), std::nullopt);
}

TEST(FaultyTransport, AffectsEveryIdentifierIfNoneIsExempt) {
  InMemoryBus bus;
  InMemoryTransport peer{bus, 4};
  InMemoryTransport inner{bus, 4};
  FaultyTransport transport{inner, 1, std::nullopt, CanFrame::max_id + 1};
  EXPECT_TRUE(transport.send(frame_with_id(0x702)));
  EXPECT_EQ(peer.receive(), frame_with_id(0x702));

  transport.inject({.kind = FaultKind::mute, .time = {}});
  for (const auto id : {0x700U, 0x702U, CanFrame::max_id}) {
    EXPECT_TRUE(transport.send(frame_with_id(id)));
    EXPECT_EQ(peer.receive(), std::nullopt);
  }
}

}  // namespace
