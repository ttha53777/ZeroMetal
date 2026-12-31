#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace zerometal {

/// Classic CAN data frame: an 11-bit identifier and up to 8 data bytes.
///
/// Every instance is valid. Extended identifiers, remote frames and CAN FD are not represented.
class CanFrame {
 public:
  static constexpr std::uint32_t max_id = 0x7FF;
  static constexpr std::size_t max_data_size = 8;

  /// An empty frame with identifier 0.
  CanFrame() = default;

  /// Copies `data` into a new frame. Returns nullopt if the identifier or data size is out of range.
  [[nodiscard]] static std::optional<CanFrame> create(std::uint32_t id,
                                                      std::span<const std::byte> data) noexcept;

  [[nodiscard]] std::uint32_t id() const noexcept { return id_; }

  /// The data bytes. The view is valid for the lifetime of this frame.
  [[nodiscard]] std::span<const std::byte> data() const& noexcept { return std::span{data_}.first(size_); }
  void data() const&& = delete;

  friend bool operator==(const CanFrame&, const CanFrame&) = default;

 private:
  std::uint32_t id_ = 0;
  std::uint8_t size_ = 0;
  // Bytes past size_ are always zero, which keeps the defaulted comparison correct.
  std::array<std::byte, max_data_size> data_{};
};

}  // namespace zerometal
