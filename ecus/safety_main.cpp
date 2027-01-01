#include <memory>

#include "bundled_ecu_main.hpp"
#include "safety_controller.hpp"

int main(int argc, char** argv) {
  using namespace zerometal;
  return ecus::bundled_ecu_main(argc, argv, {.id = EcuId::safety, .name = "safety"}, ecus::monitored_ecus,
                                [](const EcuOptions& options, SafetyTimeouts timeouts, TimePoint start) {
                                  return std::make_unique<ecus::SafetyController>(options.monitored, timeouts,
                                                                                  start);
                                });
}
