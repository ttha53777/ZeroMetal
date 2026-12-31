#pragma once

#include <string_view>

namespace zerometal {

/// Semantic version of the ZeroMetal libraries, as declared by the build system.
[[nodiscard]] std::string_view version() noexcept;

}  // namespace zerometal
