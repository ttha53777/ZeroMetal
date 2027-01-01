#include "zerometal/replay.hpp"

#include <cstddef>
#include <utility>

#include "zerometal/ecu.hpp"
#include "zerometal/transport.hpp"

namespace zerometal {
namespace {

/// Takes the place of the network: plays back one cycle at a time and compares what is sent.
class ReplayTransport final : public Transport {
 public:
  ReplayTransport(TimePoint start, ReplayResult& result) : start_{start}, result_{&result} {}

  void begin_cycle(CapturedCycle cycle) {
    cycle_ = std::move(cycle);
    next_ = 0;
    ++result_->cycles;
  }

  void end_cycle() {
    if (next_ < cycle_.frames.size()) {
      differ(std::nullopt);
    }
  }

  [[nodiscard]] std::optional<CanFrame> receive() override {
    if (!has_next() || cycle_.frames[next_].use != FrameUse::received) {
      return std::nullopt;
    }
    ++result_->received;
    return cycle_.frames[next_++].frame;
  }

  [[nodiscard]] bool send(const CanFrame& frame) override {
    if (!has_next()) {
      // What the ECU would have done after the end of an incomplete cycle is not known.
      if (cycle_.complete) {
        differ(frame);
      }
      return true;
    }
    const auto& captured = cycle_.frames[next_];
    if (captured.use == FrameUse::received || captured.frame != frame) {
      differ(frame);
      return true;
    }
    ++result_->sent;
    ++next_;
    return captured.use == FrameUse::sent;
  }

  [[nodiscard]] std::uint64_t dropped_count() const noexcept override { return 0; }

 private:
  /// After a difference, the rest of the cycle is not comparable.
  [[nodiscard]] bool has_next() const { return !result_->difference && next_ < cycle_.frames.size(); }

  void differ(const std::optional<CanFrame>& sent) {
    if (!result_->difference) {
      result_->difference = {
          .cycle = result_->cycles,
          .time = cycle_.time - start_,
          .captured = next_ < cycle_.frames.size() ? std::optional{cycle_.frames[next_]} : std::nullopt,
          .sent = sent};
    }
  }

  TimePoint start_;
  ReplayResult* result_;
  CapturedCycle cycle_{};
  std::size_t next_ = 0;
};

}  // namespace

ReplayResult replay(CaptureReader& capture, const EcuOptions& options,
                    const ControllerFactory& make_controller, const StateObserver& on_state) {
  const auto start = capture.header().start;
  ReplayResult result;
  ReplayTransport transport{start, result};
  const auto controller = make_controller(options, start);
  Ecu ecu{options.id, *controller, transport, options.cycles_per_heartbeat};
  auto state = ecu.state();
  while (!result.difference) {
    auto cycle = capture.next();
    if (!cycle) {
      break;
    }
    const auto now = cycle->time;
    transport.begin_cycle(*std::move(cycle));
    ecu.run_cycle(now);
    transport.end_cycle();
    if (ecu.state() != state) {
      state = ecu.state();
      on_state(now - start, state);
    }
  }
  return result;
}

}  // namespace zerometal
