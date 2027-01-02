#include "zerometal/faulty_transport.hpp"

#include <stdexcept>

namespace zerometal {
namespace {

/// Removes the last data byte. A frame without data is returned unchanged.
CanFrame truncate(const CanFrame& frame) {
  const auto data = frame.data();
  return CanFrame::create(frame.id(), data.first(data.empty() ? 0 : data.size() - 1)).value_or(frame);
}

}  // namespace

FaultyTransport::FaultyTransport(Transport& transport, std::uint32_t seed,
                                 std::optional<std::uint32_t> never_frozen_id, std::uint32_t first_exempt_id)
    : transport_{&transport},
      random_{seed},
      never_frozen_id_{never_frozen_id},
      first_exempt_id_{first_exempt_id} {
  delayed_.reserve(max_delayed_frames);
}

void FaultyTransport::inject(const Fault& fault) {
  switch (fault.kind) {
    case FaultKind::crash:
    case FaultKind::overrun:
      throw std::invalid_argument{"FaultyTransport: not a fault of the transport"};
    case FaultKind::mute:
      muted_ = true;
      break;
    case FaultKind::freeze:
      frozen_ = true;
      break;
    case FaultKind::drop:
      drop_percent_ = fault.percent;
      break;
    case FaultKind::malform:
      malform_percent_ = fault.percent;
      break;
    case FaultKind::delay:
      delay_ = fault.delay;
      break;
  }
}

bool FaultyTransport::advance(TimePoint now) {
  now_ = now;
  auto next = delayed_.begin();
  while (next != delayed_.end() && next->due <= now && transport_->send(next->frame)) {
    ++next;
  }
  delayed_.erase(delayed_.begin(), next);
  return delayed_.empty() || delayed_.front().due > now;
}

std::optional<TimePoint> FaultyTransport::next_release() const noexcept {
  return delayed_.empty() ? std::nullopt : std::optional{delayed_.front().due};
}

bool FaultyTransport::send(const CanFrame& frame) {
  if (frame.id() >= first_exempt_id_) {
    return transport_->send(frame);
  }
  // Checked first, so that a frame that is refused and sent again is not put to chance twice.
  if (delay_ > Duration::zero() && delayed_.size() == max_delayed_frames) {
    return false;
  }
  if (muted_ || is_chosen(drop_percent_)) {
    return true;
  }
  const auto& current = frozen_ && frame.id() != never_frozen_id_ ? frozen(frame) : frame;
  const auto outgoing = is_chosen(malform_percent_) ? truncate(current) : current;
  if (delay_ == Duration::zero()) {
    return transport_->send(outgoing);
  }
  delayed_.push_back({.due = now_ + delay_, .frame = outgoing});
  return true;
}

std::optional<CanFrame> FaultyTransport::receive() { return transport_->receive(); }

std::uint64_t FaultyTransport::dropped_count() const noexcept { return transport_->dropped_count(); }

const CanFrame& FaultyTransport::frozen(const CanFrame& frame) {
  return frozen_frames_.try_emplace(frame.id(), frame).first->second;
}

bool FaultyTransport::is_chosen(std::uint32_t percent) {
  // The standard fixes the output of mt19937 but not that of its distributions.
  return percent > 0 && random_() % 100 < percent;
}

}  // namespace zerometal
