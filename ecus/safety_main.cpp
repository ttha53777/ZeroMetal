#include "bundled_ecu_main.hpp"
#include "safety_controller.hpp"

int main(int argc, char** argv) {
  using namespace zerometal::ecus;
  return bundled_ecu_main<SafetyController>(argc, argv, {.id = zerometal::EcuId::safety, .name = "safety"},
                                            monitored_ecus);
}
