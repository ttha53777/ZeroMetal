#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

#include "boot_options.hpp"

namespace zerometal::cli {

/// Describes where a configuration is wrong and why.
class ConfigError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Parses the JSON format described in docs/configuration.md. Paths are returned as written. What it leaves
/// out keeps the value in a default-constructed BootOptions. Does not check for conflicts between faults; see
/// find_conflict(). Throws ConfigError.
[[nodiscard]] BootOptions parse_config(std::string_view text);

/// Reads and parses a file of at most 1 MiB. Relative paths in it start from its directory. Throws
/// ConfigError, with the path in its message.
[[nodiscard]] BootOptions load_config(const std::string& path);

}  // namespace zerometal::cli
