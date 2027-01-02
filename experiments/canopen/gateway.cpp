// Forwards CAN frames between two interfaces and applies faults on the way, so that the programs on both
// sides need not know about ZeroMetal. A proof of concept; see README.md.

#include <array>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "zerometal/can_frame.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/duration.hpp"
#include "zerometal/fault.hpp"
#include "zerometal/faulty_transport.hpp"
#include "zerometal/physical_signal.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace {

using namespace std::chrono_literals;

volatile std::sig_atomic_t stop_requested = 0;

struct Options {
  std::array<std::string, 2> interfaces;
  /// For each interface, the faults of the frames that come from it.
  std::array<std::vector<zerometal::Fault>, 2> faults;
  std::optional<zerometal::Duration> clear_time;
  std::uint32_t first_exempt_id = zerometal::CanFrame::max_id + 1;
};

std::optional<Options> parse(const std::vector<std::string>& arguments) {
  if (arguments.size() < 2) {
    return std::nullopt;
  }
  Options options;
  options.interfaces = {arguments[0], arguments[1]};
  for (std::size_t i = 2; i < arguments.size(); ++i) {
    const auto& name = arguments[i];
    if (name == "--exempt-physical-signals") {
      options.first_exempt_id = zerometal::first_physical_signal_id;
      continue;
    }
    if (++i == arguments.size()) {
      return std::nullopt;
    }
    if (name == "--clear-at") {
      options.clear_time = zerometal::parse_duration(arguments[i]);
      if (!options.clear_time) {
        return std::nullopt;
      }
    } else if (name == "--fault-from-1" || name == "--fault-from-2") {
      const auto fault = zerometal::parse_fault(arguments[i]);
      if (!fault || fault->kind == zerometal::FaultKind::crash ||
          fault->kind == zerometal::FaultKind::overrun) {
        return std::nullopt;
      }
      options.faults.at(name.back() == '1' ? 0 : 1).push_back(*fault);
    } else {
      return std::nullopt;
    }
  }
  return options;
}

/// Prints an event with the time on the clock that candump uses.
void report(const std::string& event) {
  const auto now = std::chrono::duration<double>{std::chrono::system_clock::now().time_since_epoch()};
  std::printf("%.6f %s\n", now.count(), event.c_str());
  std::fflush(stdout);
}

/// One direction: everything received from `source` is sent to `destination`, subject to faults.
class Direction {
 public:
  Direction(zerometal::Transport& source, zerometal::Transport& destination, std::uint32_t seed,
            std::uint32_t first_exempt_id, std::vector<zerometal::Fault> faults)
      : source_{&source},
        destination_{&destination},
        seed_{seed},
        first_exempt_id_{first_exempt_id},
        faults_{std::move(faults)},
        faulty_{std::in_place, destination, seed, std::nullopt, first_exempt_id} {}

  void step(zerometal::TimePoint now, zerometal::Duration elapsed) {
    std::erase_if(faults_, [&](const zerometal::Fault& fault) {
      if (fault.time > elapsed) {
        return false;
      }
      faulty_->inject(fault);
      report("fault " + zerometal::format_fault_without_time(fault));
      return true;
    });
    static_cast<void>(faulty_->advance(now));
    while (const auto frame = source_->receive()) {
      if (!faulty_->send(*frame)) {
        ++refused_;
      }
    }
  }

  /// Ends all faults. Frames still held by a delay are lost.
  void clear() { faulty_.emplace(*destination_, seed_, std::nullopt, first_exempt_id_); }

  /// Frames lost although no fault asked for it.
  [[nodiscard]] std::uint64_t lost() const { return refused_ + source_->dropped_count(); }

 private:
  zerometal::Transport* source_;
  zerometal::Transport* destination_;
  std::uint32_t seed_;
  std::uint32_t first_exempt_id_;
  std::vector<zerometal::Fault> faults_;
  std::optional<zerometal::FaultyTransport> faulty_;
  std::uint64_t refused_ = 0;
};

void run(const Options& options) {
  // A socket does not receive what it sent itself, so frames do not go round in circles.
  zerometal::SocketCanTransport first{options.interfaces[0]};
  zerometal::SocketCanTransport second{options.interfaces[1]};
  Direction from_first{first, second, 1, options.first_exempt_id, options.faults[0]};
  Direction from_second{second, first, 2, options.first_exempt_id, options.faults[1]};

  report("started");
  const auto start = std::chrono::steady_clock::now();
  auto clear_time = options.clear_time;
  while (stop_requested == 0) {
    const auto now = std::chrono::steady_clock::now();
    if (clear_time && now - start >= *clear_time) {
      from_first.clear();
      from_second.clear();
      clear_time.reset();
      report("cleared");
    }
    from_first.step(now, now - start);
    from_second.step(now, now - start);
    std::this_thread::sleep_for(200us);
  }
  report("stopped lost=" + std::to_string(from_first.lost() + from_second.lost()));
}

}  // namespace

int main(int argc, char** argv) {
  try {
    const auto options = parse({argv + 1, argv + argc});
    if (!options) {
      std::fputs(
          "usage: canopen-gateway <interface 1> <interface 2> [--fault-from-1 <fault>]\n"
          "                       [--fault-from-2 <fault>] [--clear-at <time>] [--exempt-physical-signals]\n"
          "A fault is mute@2s, freeze@2s, drop@2s=30%, malform@2s=30% or delay@2s=50ms.\n",
          stderr);
      return 2;
    }
    std::signal(SIGINT, [](int) { stop_requested = 1; });
    std::signal(SIGTERM, [](int) { stop_requested = 1; });
    run(*options);
    return 0;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "canopen-gateway: %s\n", error.what());
    return 1;
  }
}
