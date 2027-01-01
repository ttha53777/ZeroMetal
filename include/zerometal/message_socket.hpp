#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace zerometal {

/// Non-blocking messages over connected Unix sockets of type SOCK_SEQPACKET, which keep messages apart.
/// Available on Linux only.

inline constexpr std::size_t max_message_size = std::size_t{16} * 1024;

/// Returns false if the message could not be sent: the other side is gone or does not keep up, or the message
/// is empty or longer than max_message_size.
[[nodiscard]] bool send_message(int socket, std::string_view message) noexcept;

/// Returns nullopt if no message is waiting, and an empty one if the other side has closed the connection.
/// Throws std::system_error if the descriptor is not such a socket or the message is too long.
[[nodiscard]] std::optional<std::string> receive_message(int socket);

}  // namespace zerometal
