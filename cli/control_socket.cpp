#include "control_socket.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "zerometal/message_socket.hpp"

namespace zerometal::cli {
namespace {

using std::chrono::steady_clock;

constexpr std::string_view success_prefix = "ok ";
constexpr std::string_view error_prefix = "error ";

[[noreturn]] void throw_error(const std::string& what) {
  throw std::system_error{errno, std::system_category(), what};
}

/// The same for every shell of a user, unlike directories named by environment variables.
std::string control_directory() { return "/tmp/zerometal-" + std::to_string(::geteuid()); }

/// Anyone can create files in /tmp, so a directory with the right name may still belong to someone else.
bool is_private_directory(const std::string& path) {
  struct stat status {};
  constexpr mode_t access_by_others = 077;
  return ::lstat(path.c_str(), &status) == 0 && S_ISDIR(status.st_mode) && status.st_uid == ::geteuid() &&
         (status.st_mode & access_by_others) == 0;
}

std::string socket_path(const std::string& interface) {
  // The kernel limits names of interfaces to 15 characters and excludes slashes.
  constexpr std::size_t max_length = 15;
  if (interface.empty() || interface.size() > max_length || interface.find('/') != std::string::npos) {
    throw std::runtime_error{"invalid interface name: " + interface};
  }
  return control_directory() + "/" + interface + ".sock";
}

FileDescriptor make_socket() {
  FileDescriptor socket{::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)};
  if (socket.get() < 0) {
    throw_error("cannot create the control socket");
  }
  return socket;
}

/// Calls bind() or connect() with the address for a path, which socket_path() keeps short enough.
template <typename Function>
int with_address(Function function, const FileDescriptor& socket, const std::string& path) {
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  std::memcpy(address.sun_path, path.c_str(),  // NOLINT(*-array-to-pointer-decay)
              std::min(path.size(), sizeof(address.sun_path) - 1));
  // The socket API takes every kind of address through this type.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  return function(socket.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address));
}

/// True if a process is listening. A full queue of connections also shows that one is.
bool connect_to(const FileDescriptor& socket, const std::string& path) {
  return with_address(::connect, socket, path) == 0 || errno == EAGAIN;
}

void reply(const FileDescriptor& connection, std::string_view prefix, std::string_view text) noexcept {
  try {
    static_cast<void>(send_message(connection.get(), std::string{prefix}.append(text)));
  } catch (const std::bad_alloc&) {
    return;  // The sender sees that the connection was closed.
  }
}

}  // namespace

ControlRequest::ControlRequest(std::string text, FileDescriptor connection)
    : text_{std::move(text)}, connection_{std::move(connection)} {}

void ControlRequest::succeed(std::string_view result) const noexcept {
  reply(connection_, success_prefix, result);
}

void ControlRequest::fail(std::string_view error) const noexcept { reply(connection_, error_prefix, error); }

ControlServer::ControlServer(const std::string& interface)
    : path_{socket_path(interface)}, socket_{make_socket()} {
  const auto directory = control_directory();
  constexpr mode_t only_owner = 0700;
  if (::mkdir(directory.c_str(), only_owner) != 0 && errno != EEXIST) {
    throw_error("cannot create " + directory);
  }
  if (!is_private_directory(directory)) {
    throw std::runtime_error{directory + " can be accessed by other users"};
  }
  if (connect_to(make_socket(), path_)) {
    throw std::runtime_error{path_ + " is in use by another boot"};
  }
  if (::unlink(path_.c_str()) != 0 && errno != ENOENT) {
    throw_error("cannot remove " + path_);
  }
  if (with_address(::bind, socket_, path_) != 0) {
    throw_error("cannot create " + path_);
  }
  if (::listen(socket_.get(), static_cast<int>(max_connections)) != 0) {
    const int error = errno;
    ::unlink(path_.c_str());
    throw std::system_error{error, std::system_category(), "cannot listen on " + path_};
  }
}

ControlServer::~ControlServer() { ::unlink(path_.c_str()); }

std::vector<ControlRequest> ControlServer::poll() {
  constexpr std::chrono::seconds patience{1};
  const auto now = steady_clock::now();
  while (connections_.size() < max_connections) {
    FileDescriptor connection{::accept4(socket_.get(), nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK)};
    if (connection.get() < 0) {
      break;  // None is waiting, or one that failed already; the next call tries again.
    }
    connections_.push_back({.socket = std::move(connection), .accepted_at = now});
  }

  std::vector<ControlRequest> requests;
  std::vector<Connection> waiting;
  for (auto& connection : connections_) {
    std::optional<std::string> text;
    try {
      text = receive_message(connection.socket.get());
    } catch (const std::system_error&) {
      continue;
    }
    if (!text) {
      if (now - connection.accepted_at < patience) {
        waiting.push_back(std::move(connection));
      }
    } else if (!text->empty()) {
      requests.emplace_back(std::move(*text), std::move(connection.socket));
    }
  }
  connections_ = std::move(waiting);
  return requests;
}

std::string send_control_request(const std::string& interface, std::string_view request) {
  constexpr std::chrono::milliseconds timeout = std::chrono::seconds{10};
  const auto path = socket_path(interface);
  const auto socket = make_socket();
  if (!is_private_directory(control_directory()) || !connect_to(socket, path)) {
    throw std::runtime_error{"you are not running a vehicle on " + interface};
  }
  if (!send_message(socket.get(), request)) {
    throw std::runtime_error{"cannot send the request to boot"};
  }
  pollfd reply_ready{.fd = socket.get(), .events = POLLIN, .revents = 0};
  const int ready = ::poll(&reply_ready, 1, static_cast<int>(timeout.count()));
  const auto message = ready > 0 ? receive_message(socket.get()) : std::nullopt;
  if (!message) {
    throw std::runtime_error{"boot did not reply"};
  }
  if (message->starts_with(success_prefix)) {
    return message->substr(success_prefix.size());
  }
  throw std::runtime_error{message->starts_with(error_prefix) ? message->substr(error_prefix.size())
                                                              : "boot ended without a reply"};
}

}  // namespace zerometal::cli
