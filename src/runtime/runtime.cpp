#include "zerometal/runtime.hpp"

#include <fcntl.h>
#include <sys/socket.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

#include "zerometal/message_socket.hpp"

namespace zerometal {

Runtime::Runtime(const std::vector<EcuProcessSpec>& ecus) {
  ecus_.reserve(ecus.size());
  for (const auto& spec : ecus) {
    if (std::ranges::find(ecus_, spec.name, &Ecu::name) != ecus_.end()) {
      throw std::invalid_argument{"Runtime: duplicate ECU " + spec.name};
    }
    std::array<int, 2> ends{};
    if (::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, ends.data()) != 0) {
      throw std::system_error{errno, std::system_category(), "Runtime: cannot create a socket"};
    }
    FileDescriptor socket{ends[0]};
    const FileDescriptor ecu_socket{ends[1]};
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): the only way to open a file without buffering.
    const FileDescriptor nothing{spec.has_messages ? -1 : ::open("/dev/null", O_RDONLY | O_CLOEXEC)};
    if (!spec.has_messages && nothing.get() < 0) {
      throw std::system_error{errno, std::system_category(), "Runtime: cannot open /dev/null"};
    }
    ecus_.push_back({.name = spec.name,
                     .socket = std::move(socket),
                     .process = ChildProcess{spec.executable, spec.arguments,
                                             spec.has_messages ? ecu_socket.get() : nothing.get()}});
  }
}

std::vector<EcuExit> Runtime::poll() {
  std::vector<EcuExit> exits;
  collect(exits);
  return exits;
}

void Runtime::signal(std::string_view name, int number) { ecus_[index_of(name)].process.signal(number); }

bool Runtime::send(std::string_view name, std::string_view message) {
  return send_message(ecus_[index_of(name)].socket.get(), message);
}

std::optional<std::string> Runtime::receive(std::string_view name) {
  auto message = receive_message(ecus_[index_of(name)].socket.get());
  // An empty message only says that the ECU has closed its end, which poll() reports if it ended.
  return message && !message->empty() ? std::move(message) : std::nullopt;
}

pid_t Runtime::process_id(std::string_view name) const { return ecus_[index_of(name)].process.id(); }

std::size_t Runtime::index_of(std::string_view name) const {
  const auto ecu = std::ranges::find(ecus_, name, &Ecu::name);
  if (ecu == ecus_.end()) {
    throw std::invalid_argument{"Runtime: no ECU named " + std::string{name}};
  }
  return static_cast<std::size_t>(ecu - ecus_.begin());
}

std::vector<EcuExit> Runtime::shutdown(Duration grace_period) {
  constexpr std::chrono::milliseconds poll_interval{1};
  const auto deadline = std::chrono::steady_clock::now() + grace_period;
  std::vector<EcuExit> exits;
  bool killed = false;

  signal_all(SIGTERM);
  while (collect(exits)) {
    if (!killed && std::chrono::steady_clock::now() >= deadline) {
      signal_all(SIGKILL);
      killed = true;
    }
    std::this_thread::sleep_for(poll_interval);
  }
  return exits;
}

bool Runtime::collect(std::vector<EcuExit>& exits) {
  bool any_running = false;
  for (auto& ecu : ecus_) {
    const auto status = ecu.process.poll();
    if (!status) {
      any_running = true;
    } else if (!ecu.exit_reported) {
      ecu.exit_reported = true;
      exits.push_back({.name = ecu.name, .status = *status});
    }
  }
  return any_running;
}

void Runtime::signal_all(int number) {
  for (auto& ecu : ecus_) {
    ecu.process.signal(number);
  }
}

}  // namespace zerometal
