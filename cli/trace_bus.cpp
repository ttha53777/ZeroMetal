#include <chrono>
#include <ostream>
#include <thread>

#include "cli.hpp"
#include "stop_signal.hpp"
#include "trace.hpp"
#include "zerometal/socketcan_transport.hpp"

namespace zerometal::cli {

int trace_bus(const BootOptions& options, std::ostream& out, std::ostream& err) {
  using std::chrono::steady_clock;
  constexpr std::chrono::milliseconds poll_interval{10};

  SocketCanTransport bus{options.interface, SocketCanTransport::Timestamps::on};
  handle_stop_signals();
  TracePrinter printer{options.vehicle, out};
  const auto start = steady_clock::now();
  while (!stop_requested() && out && (!options.duration || steady_clock::now() - start < *options.duration)) {
    while (const auto entry = bus.receive_with_time()) {
      printer.print(*entry);
    }
    out.flush();
    std::this_thread::sleep_for(poll_interval);
  }
  if (const auto lost = bus.dropped_count(); lost > 0) {
    err << "zerometal: lost " << lost << " frames\n";
  }
  return out ? exit_success : exit_failure;
}

}  // namespace zerometal::cli
