#include "stop_signal.hpp"

#include <cerrno>
#include <csignal>
#include <system_error>

namespace zerometal::cli {
namespace {

// A signal handler can only communicate through a global of this type.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
volatile std::sig_atomic_t stop_signal_received = 0;

extern "C" void record_stop_signal(int /*signal*/) { stop_signal_received = 1; }

}  // namespace

void handle_stop_signals() {
  if (std::signal(SIGINT, record_stop_signal) == SIG_ERR ||
      std::signal(SIGTERM, record_stop_signal) == SIG_ERR) {
    throw std::system_error{errno, std::system_category(), "cannot install signal handlers"};
  }
}

bool stop_requested() noexcept { return stop_signal_received != 0; }

}  // namespace zerometal::cli
