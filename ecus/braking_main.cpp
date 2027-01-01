#include <array>
#include <memory>

#include "actuator_controller.hpp"
#include "bundled_ecu_main.hpp"

int main(int argc, char** argv) {
  using namespace zerometal;
  return ecus::bundled_ecu_main(argc, argv, {.id = EcuId::braking, .name = "braking"},
                                std::array{EcuId::safety},
                                [](const EcuOptions& options, SafetyTimeouts timeouts, TimePoint start) {
                                  return std::make_unique<ecus::ActuatorController>(
                                      options.id, ecus::brake, options.monitored, timeouts, start);
                                });
}
