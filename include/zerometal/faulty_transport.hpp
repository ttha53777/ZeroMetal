#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <vector>

#include "zerometal/can_frame.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/fault.hpp"
#include "zerometal/physical_signal.hpp"
#include "zerometal/transport.hpp"

namespace zerometal {

/// Passes frames through to another transport, and applies injected faults to the outgoing ones. The
/// controller using it cannot tell. Received frames are never affected, nor by default physical signals, see
/// physical_signal.hpp. Holds a reference: the other
/// transport must outlive it.
///
/// Faults of different kinds combine. Which frames are dropped or malformed depends only on the seed and
/// the order of the frames, so a run that sends the same frames repeats the same choices.
class FaultyTransport final : public Transport {
 public:
  /// Most delayed frames held at once. Beyond it, send() reports congestion.
  static constexpr std::size_t max_delayed_frames = 1024;

  /// Frames with the identifier `never_frozen_id`, meant for heartbeats, are not affected by a freeze.
  /// Frames with identifiers from `first_exempt_id` on are not affected by any fault. On a network without
  /// physical signals, where these identifiers have another use, pass `CanFrame::max_id + 1`.
  FaultyTransport(Transport& transport, std::uint32_t seed,
                  std::optional<std::uint32_t> never_frozen_id = std::nullopt,
                  std::uint32_t first_exempt_id = first_physical_signal_id);

  /// Applies a fault from now on, replacing an earlier one of the same kind; `fault.time` is ignored.
  /// Throws std::invalid_argument for a crash or an overrun, which are not faults of the
  /// transport.
  void inject(const Fault& fault);

  /// Sets the current time, which must not decrease, and sends the delayed frames that are due. Returns
  /// false if the network did not accept them all; the rest stay queued for the next call.
  bool advance(TimePoint now);

  /// When the next delayed frame is due, or nullopt if none is waiting.
  [[nodiscard]] std::optional<TimePoint> next_release() const noexcept;

  [[nodiscard]] bool send(const CanFrame& frame) override;
  [[nodiscard]] std::optional<CanFrame> receive() override;
  [[nodiscard]] std::uint64_t dropped_count() const noexcept override;

 private:
  struct DelayedFrame {
    TimePoint due;
    CanFrame frame;
  };

  /// The first frame with the same identifier since the freeze, which is this one if there is none.
  const CanFrame& frozen(const CanFrame& frame);

  /// True for `percent` of the calls, chosen at random.
  bool is_chosen(std::uint32_t percent);

  Transport* transport_;
  std::mt19937 random_;
  TimePoint now_;
  std::optional<std::uint32_t> never_frozen_id_;
  std::uint32_t first_exempt_id_;
  bool muted_ = false;
  bool frozen_ = false;
  std::map<std::uint32_t, CanFrame> frozen_frames_;  // By identifier, so at most 2048.
  std::uint32_t drop_percent_ = 0;
  std::uint32_t malform_percent_ = 0;
  Duration delay_{};
  std::vector<DelayedFrame> delayed_;  // In the order sent. Never exceeds its initial capacity.
};

}  // namespace zerometal
