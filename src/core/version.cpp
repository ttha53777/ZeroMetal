#include "zerometal/version.hpp"

#include "zerometal/version_config.hpp"

namespace zerometal {

std::string_view version() noexcept { return detail::configured_version; }

}  // namespace zerometal
