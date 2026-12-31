#include "zerometal/can_frame.hpp"

#include <algorithm>

namespace zerometal {

std::optional<CanFrame> CanFrame::create(std::uint32_t id, std::span<const std::byte> data) noexcept {
  if (id > max_id || data.size() > max_data_size) {
    return std::nullopt;
  }
  CanFrame frame;
  frame.id_ = id;
  frame.size_ = static_cast<std::uint8_t>(data.size());
  std::ranges::copy(data, frame.data_.begin());
  return frame;
}

}  // namespace zerometal
