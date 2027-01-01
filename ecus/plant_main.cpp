#include <array>
#include <memory>

#include "bundled_ecu_main.hpp"
#include "plant_controller.hpp"

int main(int argc, char** argv) {
  using namespace zerometal;
  return ecus::bundled_ecu_main(argc, argv, {.id = EcuId{4}, .name = "plant"}, std::array{EcuId::safety},
                                [](const EcuOptions& options, SafetyTimeouts timeouts, TimePoint start) {
                                  return std::make_unique<ecus::PlantController>(options.monitored, timeouts,
                                                                                 start);
                                });
}
