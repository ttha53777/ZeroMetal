// Connects an ECU that has a CAN interface of its own to the bus, and applies faults to what the ECU sends.
// Started by `zerometal boot`. See docs/design-decisions/0006-gateway.md.

#include <poll.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <exception>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "zerometal/can_frame.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/ecu_report.hpp"
#include "zerometal/fault.hpp"
#include "zerometal/faulty_transport.hpp"
#include "zerometal/log_time.hpp"
#include "zerometal/message_socket.hpp"
#include "zerometal/protocol.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace {

using namespace zerometal;

// A signal handler can only communicate through a global of this type.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
volatile std::sig_atomic_t stop_requested = 0;

extern "C" void request_stop(int /*signal*/) { stop_requested = 1; }

TimePoint monotonic_now() { return std::chrono::steady_clock::now(); }

struct Arguments {
  std::string own_interface;  ///< That of the ECU.
  std::string bus;
  std::string name = "gateway";  ///< That of the ECU, for messages to the user.
  std::uint32_t seed = 0;
  std::optional<EcuId> id;  ///< If the ECU sends heartbeats of ZeroMetal, which a freeze then spares.
  std::optional<int> control_fd;
  std::vector<Fault> faults;  ///< In the order in which they are to be injected.
};

bool is_fault_of_network(const Fault& fault) {
  return fault.kind != FaultKind::crash && fault.kind != FaultKind::overrun;
}

/// Parses a whole number and nothing else.
template <typename Number>
std::optional<Number> parse_number(std::string_view text) {
  Number number{};
  const auto* const end = text.data() + text.size();
  const auto [parsed_to, error] = std::from_chars(text.data(), end, number);
  return error == std::errc{} && parsed_to == end ? std::optional{number} : std::nullopt;
}

/// Applies one option. Returns false if it is unknown or its value is invalid.
bool apply(std::string_view option, std::string_view value, Arguments& result) {
  if (option == "--name") {
    result.name = value;
    return !value.empty();
  }
  if (option == "--seed") {
    const auto seed = parse_number<std::uint32_t>(value);
    result.seed = seed.value_or(0);
    return seed.has_value();
  }
  if (option == "--id") {
    const auto id = parse_number<std::uint8_t>(value);
    result.id = id ? std::optional{EcuId{*id}} : std::nullopt;
    return id && *id != 0;
  }
  if (option == "--control-fd") {
    result.control_fd = parse_number<int>(value);
    return result.control_fd && *result.control_fd >= 0;
  }
  const auto fault = parse_fault(value);
  if (option != "--fault" || !fault || !is_fault_of_network(*fault)) {
    return false;
  }
  result.faults.push_back(*fault);
  return true;
}

std::optional<Arguments> parse(std::span<const std::string> arguments) {
  constexpr std::size_t interfaces = 2;
  if (arguments.size() < interfaces || arguments.size() % 2 != 0) {
    return std::nullopt;
  }
  Arguments result;
  result.own_interface = arguments[0];
  result.bus = arguments[1];
  for (auto rest = arguments.subspan(interfaces); !rest.empty(); rest = rest.subspan(2)) {
    if (!apply(rest[0], rest[1], result)) {
      return std::nullopt;
    }
  }
  std::ranges::stable_sort(result.faults, {}, &Fault::time);
  return result;
}

std::optional<std::uint32_t> heartbeat_id(std::optional<EcuId> ecu) {
  return ecu ? std::optional{encode(Heartbeat{.sender = *ecu, .state = EcuState::starting, .sequence = 0})
                                 .id()}
             : std::nullopt;
}

class Gateway {
 public:
  /// Throws std::system_error if an interface is unusable.
  explicit Gateway(const Arguments& arguments)
      : name_{arguments.name},
        control_fd_{arguments.control_fd},
        planned_{arguments.faults},
        ecu_{arguments.own_interface, SocketCanTransport::Timestamps::off,
             SocketCanTransport::UnsupportedFrames::count},
        bus_{arguments.bus},
        // Unlike the SDK, exempts no identifiers: physical signals come from the plant, which has no gateway.
        faulty_bus_{bus_, arguments.seed, heartbeat_id(arguments.id), CanFrame::max_id + 1} {}

  void run() {
    report_frames();
    const auto start = monotonic_now();
    while (stop_requested == 0) {
      const auto now = monotonic_now();
      inject_planned(now - start);
      receive_messages();
      congested_ = !faulty_bus_.advance(now);
      forward_from_ecu();
      forward_to_ecu();
      if (frames() != reported_ && now - reported_at_ >= report_interval) {
        report_frames();
      }
      wait(start);
    }
    forward_from_ecu();  // The ECU has been stopped before; what it sent last still counts.
    report_frames();
  }

 private:
  static constexpr std::chrono::milliseconds report_interval{100};

  void forward_from_ecu() {
    while (const auto frame = ecu_.receive()) {
      ++from_ecu_;
      if (!faulty_bus_.send(*frame)) {
        ++refused_;
      }
    }
  }

  /// Keeps a frame that the interface refuses, as one of a real bus does for a short time under load.
  void forward_to_ecu() {
    while (waiting_ || (waiting_ = bus_.receive())) {
      if (!ecu_.send(*waiting_)) {
        return;
      }
      waiting_.reset();
      ++to_ecu_;
    }
  }

  void inject(const Fault& fault) {
    faulty_bus_.inject(fault);
    report(fault);
    std::cerr << name_ + ": injected fault " + format_fault(fault) + " in its gateway\n";
  }

  void inject_planned(Duration now) {
    while (next_ < planned_.size() && planned_[next_].time <= now) {
      inject(planned_[next_++]);
    }
  }

  void receive_messages() {
    constexpr std::string_view command = "fault ";
    while (control_fd_) {
      const auto message = receive_message(*control_fd_);
      if (!message) {
        return;
      }
      if (message->empty()) {
        control_fd_.reset();  // Closed by the other side.
        return;
      }
      const std::string_view text{*message};
      const auto fault = text.starts_with(command) ? parse_fault(text.substr(command.size())) : std::nullopt;
      if (fault && is_fault_of_network(*fault)) {
        inject(*fault);
      } else {
        std::cerr << name_ + ": its gateway ignored an invalid message\n";
      }
    }
  }

  [[nodiscard]] ForwardedFrames frames() const {
    return {.from_ecu = from_ecu_,
            .to_ecu = to_ecu_,
            .lost = refused_ + ecu_.dropped_count() + bus_.dropped_count(),
            .unsupported = ecu_.unsupported_count()};
  }

  void report_frames() {
    const auto current = frames();
    if (report(current)) {
      reported_ = current;
    }
    reported_at_ = monotonic_now();
  }

  bool report(const decltype(EcuReport::content)& content) {
    return control_fd_ &&
           send_message(*control_fd_, format_report({.time = log_time_now(), .content = content}));
  }

  /// Returns when there is something to do, or earlier.
  void wait(TimePoint start) const {
    // Limits how long a request to stop can go unnoticed if it arrives just before the wait.
    constexpr Duration longest = std::chrono::milliseconds{10};
    constexpr Duration retry_interval = std::chrono::milliseconds{1};
    const auto now = monotonic_now();
    auto end = now + longest;
    if (next_ < planned_.size()) {
      end = std::min(end, start + planned_[next_].time);
    }
    if (const auto release = faulty_bus_.next_release(); release && !congested_) {
      end = std::min(end, *release);
    }
    if (waiting_ || congested_) {
      end = std::min(end, now + retry_interval);
    }
    const auto duration = std::max(end - now, Duration::zero());
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(duration);
    const timespec timeout{.tv_sec = seconds.count(), .tv_nsec = (duration - seconds).count()};
    // A negative descriptor is ignored. While a frame waits for the ECU, those behind it have to wait too.
    std::array<pollfd, 3> sources{
        pollfd{.fd = ecu_.descriptor(), .events = POLLIN, .revents = 0},
        pollfd{.fd = waiting_ ? -1 : bus_.descriptor(), .events = POLLIN, .revents = 0},
        pollfd{.fd = control_fd_.value_or(-1), .events = POLLIN, .revents = 0}};
    // Whatever the result, the next step finds out what has arrived or failed.
    static_cast<void>(::ppoll(sources.data(), sources.size(), &timeout, nullptr));
  }

  std::string name_;
  std::optional<int> control_fd_;
  std::vector<Fault> planned_;
  std::size_t next_ = 0;
  SocketCanTransport ecu_;
  SocketCanTransport bus_;
  FaultyTransport faulty_bus_;
  std::optional<CanFrame>
      waiting_;             ///< Received from the bus and not yet accepted by the interface of the ECU.
  bool congested_ = false;  ///< The bus does not accept a delayed frame that is due.
  std::uint64_t from_ecu_ = 0;
  std::uint64_t to_ecu_ = 0;
  std::uint64_t refused_ = 0;
  ForwardedFrames reported_{};
  TimePoint reported_at_;
};

}  // namespace

int main(int argc, char** argv) {
  const std::span given{argv, static_cast<std::size_t>(argc)};
  const std::vector<std::string> command_line(given.begin() + (given.empty() ? 0 : 1), given.end());
  const auto arguments = parse(command_line);
  if (!arguments) {
    std::cerr << "Usage: zerometal-gateway <can-interface of the ECU> <can-interface of the bus>\n"
                 "       [--name <name>] [--seed <number>] [--id <1-255>] [--control-fd <fd>]\n"
                 "       [--fault <fault>]...\n";
    return 2;
  }
  if (std::signal(SIGTERM, request_stop) == SIG_ERR || std::signal(SIGINT, request_stop) == SIG_ERR) {
    std::cerr << arguments->name + ": its gateway cannot install signal handlers\n";
    return 1;
  }
  try {
    Gateway{*arguments}.run();
    return 0;
  } catch (const std::exception& error) {
    std::cerr << arguments->name + ": its gateway failed: " + error.what() + "\n";
    return 1;
  }
}
