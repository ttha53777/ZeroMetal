#include <memory>

#include "safety_controller.hpp"
#include "vehicle.hpp"
#include "zerometal/ecu_main.hpp"

int main(int argc, char** argv) {
  using namespace zerometal;
  return ecu_main(argc, argv, {.id = EcuId::safety, .name = "safety"}, [](TimePoint start) {
    return std::make_unique<ecus::SafetyController>(ecus::monitored_ecus, ecus::safety_timeouts, start);
  });
}
