#include "zerometal/message_socket.hpp"

#include <sys/socket.h>

#include <cerrno>
#include <system_error>

namespace zerometal {

bool send_message(int socket, std::string_view message) noexcept {
  if (message.empty() || message.size() > max_message_size) {
    return false;
  }
  constexpr int flags = MSG_DONTWAIT | MSG_NOSIGNAL;
  auto size = ::send(socket, message.data(), message.size(), flags);
  while (size < 0 && errno == EINTR) {
    size = ::send(socket, message.data(), message.size(), flags);
  }
  return size >= 0;
}

std::optional<std::string> receive_message(int socket) {
  std::string message(max_message_size, '\0');
  // With MSG_TRUNC the result is the size of the message even if that exceeds the buffer.
  constexpr int flags = MSG_DONTWAIT | MSG_TRUNC;
  auto size = ::recv(socket, message.data(), message.size(), flags);
  while (size < 0 && errno == EINTR) {
    size = ::recv(socket, message.data(), message.size(), flags);
  }
  if (size < 0 && errno == EAGAIN) {
    return std::nullopt;
  }
  if (size < 0 && errno == ECONNRESET) {
    return "";
  }
  if (size < 0 || static_cast<std::size_t>(size) > max_message_size) {
    throw std::system_error{size < 0 ? errno : EMSGSIZE, std::system_category(), "cannot receive a message"};
  }
  message.resize(static_cast<std::size_t>(size));
  return message;
}

}  // namespace zerometal
