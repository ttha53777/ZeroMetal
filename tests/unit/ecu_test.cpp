#include "zerometal/ecu.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

#include "zerometal/in_memory_transport.hpp"

namespace {

using namespace zerometal;

class RecordingController final : public Controller {
 public:
  void on_frame(const CanFrame& frame, TimePoint /*now*/) override { received_.push_back(frame.id()); }
  EcuState on_cycle(TimePoint /*now*/, Transport& /*transport*/) override {
    received_at_cycle_.push_back(received_.size());
    return EcuState::operational;
  }

  [[nodiscard]] const std::vector<std::uint32_t>& received() const { return received_; }
  /// Number of frames received in total by the time each cycle ran.
  [[nodiscard]] const std::vector<std::size_t>& received_at_cycle() const { return received_at_cycle_; }

 private:
  std::vector<std::uint32_t> received_;
  std::vector<std::size_t> received_at_cycle_;
};

/// Refuses a number of frames, then accepts them.
class CongestedTransport final : public Transport {
 public:
  explicit CongestedTransport(int refusals) : refusals_{refusals} {}

  bool send(const CanFrame& frame) override {
    if (refusals_ > 0) {
      --refusals_;
      return false;
    }
    sent_.push_back(frame);
    return true;
  }
  std::optional<CanFrame> receive() override { return std::nullopt; }
  [[nodiscard]] std::uint64_t dropped_count() const noexcept override { return 0; }

  [[nodiscard]] const std::vector<CanFrame>& sent() const { return sent_; }

 private:
  int refusals_;
  std::vector<CanFrame> sent_;
};

CanFrame heartbeat(std::uint8_t sequence) {
  return encode(Heartbeat{.sender = EcuId::braking, .state = EcuState::operational, .sequence = sequence});
}

TEST(Ecu, SendsHeartbeatAtInterval) {
  RecordingController controller;
  CongestedTransport transport{0};
  Ecu ecu{EcuId::braking, controller, transport, 3};

  std::vector<std::size_t> sent_after_cycle;
  for (int cycle = 0; cycle < 7; ++cycle) {
    ecu.run_cycle(TimePoint{});
    sent_after_cycle.push_back(transport.sent().size());
  }

  EXPECT_EQ(sent_after_cycle, (std::vector<std::size_t>{1, 1, 1, 2, 2, 2, 3}));
  EXPECT_EQ(transport.sent(), (std::vector{heartbeat(0), heartbeat(1), heartbeat(2)}));
}

TEST(Ecu, RetriesHeartbeatOnCongestion) {
  RecordingController controller;
  CongestedTransport transport{2};
  Ecu ecu{EcuId::braking, controller, transport, 10};

  ecu.run_cycle(TimePoint{});
  ecu.run_cycle(TimePoint{});
  EXPECT_TRUE(transport.sent().empty());
  ecu.run_cycle(TimePoint{});

  EXPECT_EQ(transport.sent(), (std::vector{heartbeat(0)}));
}

TEST(Ecu, DeliversFramesInOrderBeforeControl) {
  InMemoryBus bus;
  InMemoryTransport peer{bus, 1};
  InMemoryTransport transport{bus, 4};
  RecordingController controller;
  Ecu ecu{EcuId::braking, controller, transport, 1};

  for (const std::uint32_t id : {3U, 1U}) {
    ASSERT_TRUE(peer.send(CanFrame::create(id, {}).value()));
  }
  EXPECT_EQ(ecu.state(), EcuState::starting);
  ecu.run_cycle(TimePoint{});

  EXPECT_EQ(controller.received(), (std::vector<std::uint32_t>{3, 1}));
  EXPECT_EQ(controller.received_at_cycle(), (std::vector<std::size_t>{2}));
  EXPECT_EQ(ecu.state(), EcuState::operational);
}

TEST(Ecu, BoundsFramesPerCycle) {
  InMemoryBus bus;
  InMemoryTransport peer{bus, 1};
  InMemoryTransport transport{bus, Ecu::max_frames_per_cycle + 1};
  RecordingController controller;
  Ecu ecu{EcuId::braking, controller, transport, 1};

  for (std::size_t count = 0; count <= Ecu::max_frames_per_cycle; ++count) {
    ASSERT_TRUE(peer.send(CanFrame{}));
  }
  ecu.run_cycle(TimePoint{});
  ecu.run_cycle(TimePoint{});

  EXPECT_EQ(controller.received_at_cycle(),
            (std::vector<std::size_t>{Ecu::max_frames_per_cycle, Ecu::max_frames_per_cycle + 1}));
}

TEST(Ecu, RejectsInvalidConfiguration) {
  RecordingController controller;
  CongestedTransport transport{0};

  EXPECT_THROW((Ecu{EcuId{0}, controller, transport, 1}), std::invalid_argument);
  EXPECT_THROW((Ecu{EcuId::braking, controller, transport, 0}), std::invalid_argument);
}

}  // namespace
