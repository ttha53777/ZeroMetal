#include <memory>

#include "actuator_controller.hpp"
#include "vehicle.hpp"
#include "zerometal/ecu_main.hpp"

int main(int argc, char** argv) {
  using namespace zerometal;
  return ecu_main(argc, argv, {.id = EcuId::propulsion, .name = "propulsion"}, [](TimePoint start) {
    return std::make_unique<ecus::ActuatorController>(ecus::safety_timeouts, start);
  });
}
