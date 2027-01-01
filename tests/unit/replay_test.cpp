#include "zerometal/replay.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "zerometal/can_log.hpp"
#include "zerometal/ecu.hpp"
#include "zerometal/in_memory_transport.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

CanFrame frame(const std::string& text) { return parse_frame(text).value(); }

/// Sends a value that depends on everything a controller may depend on: times, and frames and their cycle.
/// Enters the safe state on a request and fails on frame 7FF.
class TestController final : public Controller {
 public:
  TestController(TimePoint start, std::uint32_t offset) : start_{start}, sum_{offset} {}

  void on_frame(const CanFrame& received, TimePoint now) override {
    if (received.id() == 0x7FF) {
      throw std::runtime_error{"the controller has failed"};
    }
    safe_state_ = safe_state_ || decode_safe_state_request(received);
    sum_ = sum_ * 31 + received.id() + static_cast<std::uint32_t>((now - start_) / 1us);
  }

  EcuState on_cycle(TimePoint now, Transport& transport) override {
    const auto elapsed = static_cast<std::uint32_t>((now - start_) / 1us);
    if (!transport.send(encode(SensorValue{
            .sensor = 1, .value = static_cast<std::int32_t>(sum_ + elapsed), .counter = counter_}))) {
      sum_ = 0;
    }
    ++counter_;
    return safe_state_ ? EcuState::safe_state : EcuState::operational;
  }

 private:
  TimePoint start_;
  std::uint32_t sum_;
  std::uint8_t counter_ = 0;
  bool safe_state_ = false;
};

/// Refuses every fifth frame.
class CongestedTransport final : public Transport {
 public:
  explicit CongestedTransport(Transport& transport) : transport_{&transport} {}
  bool send(const CanFrame& sent) override { return ++count_ % 5 != 0 && transport_->send(sent); }
  std::optional<CanFrame> receive() override { return transport_->receive(); }
  [[nodiscard]] std::uint64_t dropped_count() const noexcept override { return 0; }

 private:
  Transport* transport_;
  int count_ = 0;
};

const EcuOptions options{
    .id = EcuId{2}, .name = "test", .monitored = {}, .startup_timeout = 500ms, .heartbeat_timeout = 60ms};

ControllerFactory controller(std::uint32_t offset = 0) {
  return [offset](const EcuOptions& /*options*/, TimePoint start) {
    return std::make_unique<TestController>(start, offset);
  };
}

/// Runs 100 cycles with irregular times and input. `last` is received in the 80th.
std::string make_capture(const std::string& last = "010#0101") {
  InMemoryBus bus;
  InMemoryTransport peer{bus, 1};
  InMemoryTransport own{bus, 64};
  CongestedTransport congested{own};
  std::ostringstream out;
  const TimePoint start{1234567ns};
  CapturingTransport transport{congested, out, {.program = "test", .arguments = {}, .start = start}};
  const auto instance = controller()(options, start);
  Ecu ecu{options.id, *instance, transport, options.cycles_per_heartbeat};
  auto now = start;
  for (int i = 0; i < 100; ++i) {
    for (int k = 0; k < i % 3; ++k) {
      EXPECT_TRUE(peer.send(frame("101#0" + std::to_string(k))));
    }
    if (i == 80) {
      EXPECT_TRUE(peer.send(frame(last)));
    }
    transport.begin_cycle(now);
    try {
      ecu.run_cycle(now);
    } catch (const std::runtime_error&) {
      break;  // As if the process had ended.
    }
    transport.end_cycle();
    now += 10ms + std::chrono::microseconds{i * 37 % 1000};
  }
  return out.str();
}

ReplayResult run(const std::string& capture, const ControllerFactory& factory,
                 std::vector<EcuState>* states = nullptr) {
  std::istringstream in{capture};
  CaptureReader reader{in};
  return replay(reader, options, factory, [&](Duration /*time*/, EcuState state) {
    if (states != nullptr) {
      states->push_back(state);
    }
  });
}

TEST(Replay, TheSameControllerDoesTheSame) {
  const auto capture = make_capture();
  ASSERT_NE(capture.find("\nrefused "), std::string::npos);
  std::vector<EcuState> states;
  const auto result = run(capture, controller(), &states);

  EXPECT_EQ(result.difference, std::nullopt);
  EXPECT_EQ(result.cycles, 100U);
  EXPECT_EQ(result.received, 100U);
  EXPECT_GT(result.sent, 150U);
  EXPECT_EQ(states, (std::vector{EcuState::operational, EcuState::safe_state}));
}

TEST(Replay, FindsTheFirstDifference) {
  const auto result = run(make_capture(), controller(1));
  ASSERT_TRUE(result.difference.has_value());
  EXPECT_EQ(
      *result.difference,
      (ReplayDifference{.cycle = 1,
                        .time = 0ns,
                        .captured = CapturedFrame{.use = FrameUse::sent, .frame = frame("201#0000000000")},
                        .sent = frame("201#0000000100")}));
}

TEST(Replay, NoticesChangedInput) {
  auto capture = make_capture();
  const auto cycle = capture.find("\nreceived 101#01\n");
  ASSERT_NE(cycle, std::string::npos);
  capture.replace(cycle, 16, "\nreceived 103#01");
  const auto result = run(capture, controller());
  ASSERT_TRUE(result.difference.has_value());
  EXPECT_GT(result.difference->cycle, 1U);
}

TEST(Replay, NoticesMissingAndAdditionalFrames) {
  const std::string start = "zerometal-capture 1\nprogram a\nstart 0\ncycle 0\nsent 201#0000000000\n";
  const auto missing = run(start + "sent 102#0100\nsent 102#0100\nend\n", controller());
  ASSERT_TRUE(missing.difference.has_value());
  EXPECT_EQ(missing.difference->sent, std::nullopt);
  EXPECT_EQ(missing.difference->captured->frame, frame("102#0100"));

  const auto additional = run(start + "end\n", controller());
  ASSERT_TRUE(additional.difference.has_value());
  EXPECT_EQ(additional.difference->captured, std::nullopt);
  EXPECT_EQ(additional.difference->sent, frame("102#0100"));
}

TEST(Replay, AnIncompleteCycleIsComparedAsFarAsItGoes) {
  auto capture = make_capture();
  capture.resize(capture.rfind("sent "));
  const auto result = run(capture, controller());
  EXPECT_EQ(result.difference, std::nullopt);
  EXPECT_EQ(result.cycles, 100U);
}

TEST(Replay, RepeatsTheFailureOfAController) {
  const auto capture = make_capture("7FF#");
  EXPECT_TRUE(capture.ends_with("received 7FF#\n"));
  EXPECT_THROW(static_cast<void>(run(capture, controller())), std::runtime_error);
}

}  // namespace
