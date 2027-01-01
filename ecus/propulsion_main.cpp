#include <array>

#include "actuator_controller.hpp"
#include "bundled_ecu_main.hpp"

int main(int argc, char** argv) {
  using namespace zerometal::ecus;
  return bundled_ecu_main<ActuatorController>(argc, argv,
                                              {.id = zerometal::EcuId::propulsion, .name = "propulsion"},
                                              std::array{zerometal::EcuId::safety});
}
