#pragma once

namespace zerometal::cli {

/// From now on, SIGINT and SIGTERM only make stop_requested() return true. Throws std::system_error.
void handle_stop_signals();

[[nodiscard]] bool stop_requested() noexcept;

}  // namespace zerometal::cli
