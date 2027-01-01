#include "boot_options.hpp"

#include <algorithm>

#include "zerometal/duration.hpp"

namespace zerometal::cli {

std::optional<EcuFault> parse_ecu_fault(std::string_view text, const VehicleConfig& vehicle) {
  const auto colon = text.find(':');
  const auto at = text.find('@');
  if (colon == std::string_view::npos || at == std::string_view::npos || at < colon) {
    return std::nullopt;
  }
  const auto ecu = text.substr(colon + 1, at - colon - 1);
  const auto fault = parse_fault(std::string{text.substr(0, colon)}.append(text.substr(at)));
  const bool known_ecu = std::ranges::find(vehicle.ecus, ecu, &EcuConfig::name) != vehicle.ecus.end();
  if (!known_ecu || !fault) {
    return std::nullopt;
  }
  return EcuFault{.ecu = std::string{ecu}, .fault = *fault};
}

std::optional<std::string> find_conflict(const BootOptions& options) {
  for (auto entry = options.faults.begin(); entry != options.faults.end(); ++entry) {
    const auto& [ecu, fault] = *entry;
    const auto target = std::ranges::find(options.vehicle.ecus, ecu, &EcuConfig::name);
    if (target != options.vehicle.ecus.end() && target->external) {
      return ecu + " is external, so faults cannot be injected into it";
    }
    if (options.duration && fault.time >= *options.duration) {
      return "the fault at " + format_duration(fault.time) + " is not before the end of the run";
    }
    const auto same = [&](const EcuFault& other) {
      return other.fault.kind == entry->fault.kind && other.ecu == entry->ecu;
    };
    if (std::any_of(options.faults.begin(), entry, same)) {
      return "the same fault is given twice for " + ecu;
    }
  }
  for (auto check = options.checks.begin(); check != options.checks.end(); ++check) {
    for (auto other = options.checks.begin(); other != check; ++other) {
      if (other->kind == check->kind) {
        return "the same check is given twice: " + other->text + " and " + check->text;
      }
      if (other->kind != CheckKind::stops_within && check->kind != CheckKind::stops_within) {
        return "these checks cannot both pass: " + other->text + " and " + check->text;
      }
    }
  }
  return std::nullopt;
}

}  // namespace zerometal::cli
