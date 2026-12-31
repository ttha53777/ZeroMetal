#include "zerometal/in_memory_transport.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <stdexcept>

#include "zerometal/can_frame.hpp"

namespace {

using zerometal::CanFrame;
using zerometal::InMemoryBus;
using zerometal::InMemoryTransport;

CanFrame frame_with_id(std::uint32_t id) { return CanFrame::create(id, {}).value(); }

TEST(InMemoryTransport, ReceiveReturnsNothingWhenIdle) {
  InMemoryBus bus;
  InMemoryTransport transport{bus, 4};

  EXPECT_EQ(transport.receive(), std::nullopt);
  EXPECT_EQ(transport.dropped_count(), 0U);
}

TEST(InMemoryTransport, BroadcastsToEveryPeerButNotTheSender) {
  InMemoryBus bus;
  InMemoryTransport sender{bus, 4};
  InMemoryTransport first{bus, 4};
  InMemoryTransport second{bus, 4};

  EXPECT_TRUE(sender.send(frame_with_id(0x101)));

  EXPECT_EQ(first.receive(), frame_with_id(0x101));
  EXPECT_EQ(second.receive(), frame_with_id(0x101));
  EXPECT_EQ(sender.receive(), std::nullopt);
}

TEST(InMemoryTransport, DeliversInSendOrderAcrossSenders) {
  InMemoryBus bus;
  InMemoryTransport receiver{bus, 4};
  InMemoryTransport first{bus, 4};
  InMemoryTransport second{bus, 4};

  EXPECT_TRUE(first.send(frame_with_id(3)));
  EXPECT_TRUE(second.send(frame_with_id(1)));
  EXPECT_TRUE(first.send(frame_with_id(2)));

  EXPECT_EQ(receiver.receive(), frame_with_id(3));
  EXPECT_EQ(receiver.receive(), frame_with_id(1));
  EXPECT_EQ(receiver.receive(), frame_with_id(2));
  EXPECT_EQ(receiver.receive(), std::nullopt);
}

TEST(InMemoryTransport, FullQueueDropsNewestAndCountsPerReceiver) {
  InMemoryBus bus;
  InMemoryTransport sender{bus, 1};
  InMemoryTransport small{bus, 2};
  InMemoryTransport large{bus, 4};

  for (std::uint32_t id = 1; id <= 4; ++id) {
    EXPECT_TRUE(sender.send(frame_with_id(id)));
  }

  EXPECT_EQ(small.dropped_count(), 2U);
  EXPECT_EQ(small.receive(), frame_with_id(1));
  EXPECT_EQ(small.receive(), frame_with_id(2));
  EXPECT_EQ(small.receive(), std::nullopt);
  EXPECT_EQ(large.dropped_count(), 0U);
  for (std::uint32_t id = 1; id <= 4; ++id) {
    EXPECT_EQ(large.receive(), frame_with_id(id));
  }
  EXPECT_EQ(sender.dropped_count(), 0U);
}

TEST(InMemoryTransport, KeepsOrderWhenQueueWrapsAround) {
  InMemoryBus bus;
  InMemoryTransport sender{bus, 1};
  InMemoryTransport receiver{bus, 3};

  EXPECT_TRUE(sender.send(frame_with_id(0)));
  for (std::uint32_t id = 1; id <= 10; ++id) {
    EXPECT_TRUE(sender.send(frame_with_id(id)));
    EXPECT_EQ(receiver.receive(), frame_with_id(id - 1));
  }

  EXPECT_EQ(receiver.receive(), frame_with_id(10));
  EXPECT_EQ(receiver.dropped_count(), 0U);
}

TEST(InMemoryTransport, DestroyedPeerIsDisconnected) {
  InMemoryBus bus;
  InMemoryTransport sender{bus, 1};
  std::optional<InMemoryTransport> departing{std::in_place, bus, 1};
  InMemoryTransport remaining{bus, 1};

  departing.reset();
  EXPECT_TRUE(sender.send(frame_with_id(1)));

  EXPECT_EQ(remaining.receive(), frame_with_id(1));
}

TEST(InMemoryTransport, LateJoinerDoesNotSeeEarlierFrames) {
  InMemoryBus bus;
  InMemoryTransport sender{bus, 1};
  EXPECT_TRUE(sender.send(frame_with_id(1)));

  InMemoryTransport late{bus, 1};

  EXPECT_EQ(late.receive(), std::nullopt);
}

TEST(InMemoryTransport, RejectsZeroCapacityAndLeavesBusUsable) {
  InMemoryBus bus;
  EXPECT_THROW((InMemoryTransport{bus, 0}), std::invalid_argument);

  InMemoryTransport sender{bus, 1};
  EXPECT_TRUE(sender.send(frame_with_id(1)));
}

}  // namespace
