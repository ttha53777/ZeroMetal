#include "vehicle_config.hpp"

#include "vehicle.hpp"

namespace zerometal::cli {

VehicleConfig built_in_vehicle() {
  VehicleConfig vehicle{.ecus = {}, .timeouts = ecus::safety_timeouts};
  for (const auto& [id, name] : ecus::vehicle) {
    vehicle.ecus.push_back(
        {.name = std::string{name}, .id = id, .controller = std::string{name}, .program = {}});
  }
  return vehicle;
}

}  // namespace zerometal::cli
