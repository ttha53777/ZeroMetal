#include "zerometal/socketcan_transport.hpp"

#include <linux/can.h>
#include <linux/can/raw.h>
#include <linux/sock_diag.h>
#include <net/if.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <span>
#include <system_error>

namespace zerometal {
namespace {

[[noreturn]] void throw_error(int error, const std::string& what) {
  throw std::system_error{error, std::system_category(), "SocketCanTransport: " + what};
}

/// Reads the socket's current drop counter. Unlike SO_RXQ_OVFL, which reports drops only with a
/// later frame, this is up to date at any time.
std::optional<std::uint32_t> read_drop_counter(int socket) noexcept {
  std::array<std::uint32_t, SK_MEMINFO_VARS> info{};
  socklen_t size = sizeof(info);
  if (::getsockopt(socket, SOL_SOCKET, SO_MEMINFO, info.data(), &size) != 0) {
    return std::nullopt;
  }
  return std::get<SK_MEMINFO_DROPS>(info);
}

/// Whether CanFrame cannot represent a frame that was received.
bool is_unsupported(const canfd_frame& raw, ssize_t received) {
  return received == CANFD_MTU ||
         (received == CAN_MTU && (raw.can_id & (CAN_EFF_FLAG | CAN_RTR_FLAG | CAN_ERR_FLAG)) != 0);
}

/// Converts the result of receiving a frame. Returns nullopt if none was waiting.
std::optional<CanFrame> to_frame(const canfd_frame& raw, ssize_t received) {
  if (received < 0) {
    if (errno == EAGAIN) {
      return std::nullopt;
    }
    throw_error(errno, "receive failed");
  }

  // The filter and the default socket options only let valid frames through.
  const auto data = std::as_bytes(std::span{raw.data}).first<CAN_MAX_DLEN>();
  const std::size_t length = raw.len;
  if (received != CAN_MTU || length > data.size()) {
    throw_error(EBADMSG, "received a malformed frame");
  }
  auto frame = CanFrame::create(raw.can_id, data.first(length));
  if (!frame) {
    throw_error(EBADMSG, "received a malformed frame");
  }
  return frame;
}

}  // namespace

SocketCanTransport::SocketCanTransport(const std::string& interface, Timestamps timestamps,
                                       UnsupportedFrames unsupported)
    : socket_{::socket(PF_CAN, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, CAN_RAW)} {
  if (socket_.get() < 0) {
    throw_error(errno, "cannot open a CAN socket");
  }

  const unsigned int index = ::if_nametoindex(interface.c_str());
  if (index == 0) {
    throw_error(errno, "cannot find interface " + interface);
  }

  // Matches frames whose extended and remote flags are both clear.
  const can_filter standard_data_frames{.can_id = 0, .can_mask = CAN_EFF_FLAG | CAN_RTR_FLAG};
  if (unsupported == UnsupportedFrames::ignore &&
      ::setsockopt(socket_.get(), SOL_CAN_RAW, CAN_RAW_FILTER, &standard_data_frames,
                   sizeof(standard_data_frames)) != 0) {
    throw_error(errno, "cannot set the receive filter");
  }
  const int enable_fd_frames = unsupported == UnsupportedFrames::count ? 1 : 0;
  if (::setsockopt(socket_.get(), SOL_CAN_RAW, CAN_RAW_FD_FRAMES, &enable_fd_frames,
                   sizeof(enable_fd_frames)) != 0) {
    throw_error(errno, "cannot choose whether to receive CAN FD frames");
  }

  const int enable_timestamps = timestamps == Timestamps::on ? 1 : 0;
  if (::setsockopt(socket_.get(), SOL_SOCKET, SO_TIMESTAMP, &enable_timestamps, sizeof(enable_timestamps)) !=
      0) {
    throw_error(errno, "cannot enable timestamps");
  }

  sockaddr_can address{};
  address.can_family = AF_CAN;
  address.can_ifindex = static_cast<int>(index);
  // The sockets API takes every address type through a sockaddr pointer.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  if (::bind(socket_.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
    throw_error(errno, "cannot bind to " + interface);
  }

  // Binding to an interface that is down succeeds and leaves a pending error on the socket.
  int pending_error = 0;
  socklen_t size = sizeof(pending_error);
  if (::getsockopt(socket_.get(), SOL_SOCKET, SO_ERROR, &pending_error, &size) != 0) {
    throw_error(errno, "cannot read the state of " + interface);
  }
  if (pending_error != 0) {
    throw_error(pending_error, "cannot use " + interface);
  }

  if (!read_drop_counter(socket_.get())) {
    throw_error(errno, "cannot read the drop counter");
  }
}

bool SocketCanTransport::send(const CanFrame& frame) {
  can_frame raw{};
  raw.can_id = frame.id();
  // The kernel header keeps the length in a union with its deprecated name, can_dlc.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access)
  raw.len = static_cast<__u8>(frame.data().size());
  std::ranges::copy(frame.data(), std::as_writable_bytes(std::span{raw.data}).begin());

  if (::send(socket_.get(), &raw, sizeof(raw), 0) >= 0) {
    return true;
  }
  // The socket's send buffer or the interface's transmit queue is full.
  if (errno == EAGAIN || errno == ENOBUFS) {
    return false;
  }
  throw_error(errno, "send failed");
}

std::optional<CanFrame> SocketCanTransport::receive() {
  while (true) {
    canfd_frame raw{};
    const auto received = ::recv(socket_.get(), &raw, sizeof(raw), 0);
    if (!is_unsupported(raw, received)) {
      return to_frame(raw, received);
    }
    ++unsupported_count_;
  }
}

std::optional<TimedFrame> SocketCanTransport::receive_with_time() {
  canfd_frame raw{};
  iovec buffer{.iov_base = &raw, .iov_len = sizeof(raw)};
  alignas(cmsghdr) std::array<std::byte, CMSG_SPACE(sizeof(timeval))> control{};
  msghdr message{};
  message.msg_iov = &buffer;
  message.msg_iovlen = 1;
  message.msg_control = control.data();
  message.msg_controllen = control.size();
  auto received = ::recvmsg(socket_.get(), &message, 0);
  while (is_unsupported(raw, received)) {
    ++unsupported_count_;
    message.msg_controllen = control.size();
    received = ::recvmsg(socket_.get(), &message, 0);
  }
  const auto frame = to_frame(raw, received);
  if (!frame) {
    return std::nullopt;
  }

  const auto* const header = CMSG_FIRSTHDR(&message);
  if (header == nullptr || header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_TIMESTAMP) {
    throw_error(ENODATA, "received a frame without timestamp");
  }
  timeval time{};
  std::memcpy(&time, CMSG_DATA(header), sizeof(time));
  return TimedFrame{
      .time = LogTime{std::chrono::seconds{time.tv_sec} + std::chrono::microseconds{time.tv_usec}},
      .frame = *frame};
}

std::uint64_t SocketCanTransport::dropped_count() const noexcept {
  // Cannot fail here: the constructor verified that the socket supports it.
  return read_drop_counter(socket_.get()).value_or(0);
}

}  // namespace zerometal
