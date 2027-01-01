#include "zerometal/faulty_transport.hpp"

#include <gtest/gtest.h>

#include <optional>

#include "zerometal/can_frame.hpp"
#include "zerometal/in_memory_transport.hpp"

namespace {

using zerometal::CanFrame;
using zerometal::FaultyTransport;
using zerometal::InMemoryBus;
using zerometal::InMemoryTransport;

TEST(FaultyTransport, DiscardsOnlyOutgoingFramesOnceMuted) {
  const auto frame = CanFrame::create(0x101, {}).value();
  InMemoryBus bus;
  InMemoryTransport peer{bus, 1};
  InMemoryTransport inner{bus, 1};
  FaultyTransport transport{inner};

  EXPECT_TRUE(transport.send(frame));
  EXPECT_EQ(peer.receive(), frame);

  transport.mute();
  EXPECT_TRUE(transport.send(frame));
  EXPECT_EQ(peer.receive(), std::nullopt);

  EXPECT_TRUE(peer.send(frame));
  EXPECT_TRUE(peer.send(frame));
  EXPECT_EQ(transport.receive(), frame);
  EXPECT_EQ(transport.dropped_count(), 1U);
}

}  // namespace
