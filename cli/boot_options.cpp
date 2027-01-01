#include "boot_options.hpp"

#include <algorithm>

#include "vehicle.hpp"
#include "zerometal/duration.hpp"

namespace zerometal::cli {

std::optional<Fault> parse_fault(std::string_view text) {
  const auto colon = text.find(':');
  const auto at = text.find('@');
  if (colon == std::string_view::npos || at == std::string_view::npos || at < colon) {
    return std::nullopt;
  }
  const auto kind = text.substr(0, colon);
  const auto ecu = text.substr(colon + 1, at - colon - 1);
  const auto time = parse_duration(text.substr(at + 1));
  const bool known_ecu =
      std::ranges::find(ecus::vehicle, ecu, &ecus::VehicleEcu::name) != ecus::vehicle.end();
  if ((kind != "crash" && kind != "mute") || !known_ecu || !time) {
    return std::nullopt;
  }
  return Fault{
      .kind = kind == "crash" ? FaultKind::crash : FaultKind::mute, .ecu = std::string{ecu}, .time = *time};
}

std::optional<std::string> find_conflict(const BootOptions& options) {
  for (auto fault = options.faults.begin(); fault != options.faults.end(); ++fault) {
    if (options.duration && fault->time >= *options.duration) {
      return "the fault at " + format_duration(fault->time) + " is not before the end of the run";
    }
    const auto same = [&](const Fault& other) {
      return other.kind == fault->kind && other.ecu == fault->ecu;
    };
    if (std::any_of(options.faults.begin(), fault, same)) {
      return "the same fault is given twice for " + fault->ecu;
    }
  }
  return std::nullopt;
}

}  // namespace zerometal::cli
