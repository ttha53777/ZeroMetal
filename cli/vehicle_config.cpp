#include "vehicle_config.hpp"

#include <algorithm>

#include "vehicle.hpp"

namespace zerometal::cli {

std::string name_of(EcuId id, const VehicleConfig& vehicle) {
  const auto ecu = std::ranges::find(vehicle.ecus, std::optional{id}, &EcuConfig::id);
  return ecu != vehicle.ecus.end() ? ecu->name : "ECU " + std::to_string(static_cast<unsigned int>(id));
}

VehicleConfig built_in_vehicle() {
  VehicleConfig vehicle{.ecus = {}, .timeouts = ecus::safety_timeouts};
  for (const auto& [id, name] : ecus::vehicle) {
    vehicle.ecus.push_back(
        {.name = std::string{name}, .id = id, .controller = std::string{name}, .program = {}});
  }
  return vehicle;
}

}  // namespace zerometal::cli
