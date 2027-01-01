#pragma once

#include <map>
#include <string>
#include <vector>

#include "zerometal/runtime.hpp"

namespace zerometal::testing {

/// Maps each ECU to "exit <code>" or "signal <number>". Exits are reported in the order they happen,
/// which tests cannot predict, and GoogleTest cannot print them.
inline std::map<std::string, std::string> describe(const std::vector<EcuExit>& exits) {
  std::map<std::string, std::string> result;
  for (const auto& [name, status] : exits) {
    result[name] = (status.signaled ? "signal " : "exit ") + std::to_string(status.value);
  }
  return result;
}

}  // namespace zerometal::testing
