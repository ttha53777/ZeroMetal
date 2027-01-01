#include "boot_options.hpp"

#include <algorithm>
#include <set>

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

std::optional<std::string> reason_against(FaultKind fault, const EcuConfig& ecu) {
  if (ecu.external && ecu.interface.empty()) {
    return ecu.name + " is external, so faults cannot be injected into it";
  }
  if (ecu.external && fault == FaultKind::crash) {
    return ecu.name + " is external, so it cannot be crashed";
  }
  if (!ecu.has_messages() && fault == FaultKind::overrun) {
    return ecu.name + " does not use the SDK, so its control cycles cannot be made longer";
  }
  return std::nullopt;
}

namespace {

/// Two ECUs on one interface would hear each other without a gateway between them.
std::optional<std::string> find_shared_interface(const BootOptions& options) {
  std::set<std::string_view> interfaces{options.interface};
  for (const auto& ecu : options.vehicle.ecus) {
    if (!ecu.interface.empty() && !interfaces.insert(ecu.interface).second) {
      return ecu.name + " needs an interface of its own, but " + ecu.interface + " is already in use";
    }
  }
  return std::nullopt;
}

std::optional<std::string> find_check_conflict(const BootOptions& options) {
  const auto& ecus = options.vehicle.ecus;
  const auto stateless = std::ranges::find_if(ecus, [](const EcuConfig& ecu) { return !ecu.id; });
  for (auto check = options.checks.begin(); check != options.checks.end(); ++check) {
    if (check->kind != CheckKind::stops_within && stateless != ecus.end()) {
      return check->text + " needs the state of every ECU, and that of " + stateless->name + " is not known";
    }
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

}  // namespace

std::optional<std::string> find_conflict(const BootOptions& options) {
  if (auto shared = find_shared_interface(options)) {
    return shared;
  }
  for (auto entry = options.faults.begin(); entry != options.faults.end(); ++entry) {
    const auto& [ecu, fault] = *entry;
    const auto target = std::ranges::find(options.vehicle.ecus, ecu, &EcuConfig::name);
    if (target != options.vehicle.ecus.end()) {
      if (auto reason = reason_against(fault.kind, *target)) {
        return reason;
      }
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
  return find_check_conflict(options);
}

}  // namespace zerometal::cli
