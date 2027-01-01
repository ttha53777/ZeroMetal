#include "vehicle_status.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <sstream>
#include <string>

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

constexpr TimePoint start{};

void hear(cli::VehicleStatus& vehicle, EcuId sender, EcuState state, TimePoint time) {
  vehicle.on_frame(encode(Heartbeat{.sender = sender, .state = state, .sequence = 0}), time);
}

cli::VehicleStatus operational_vehicle() {
  cli::VehicleStatus vehicle;
  hear(vehicle, EcuId::safety, EcuState::operational, start);
  hear(vehicle, EcuId::braking, EcuState::operational, start);
  hear(vehicle, EcuId::propulsion, EcuState::operational, start);
  return vehicle;
}

std::string print(const cli::VehicleStatus& vehicle, TimePoint now) {
  std::ostringstream out;
  vehicle.print(out, now);
  return out.str();
}

TEST(VehicleStatus, OperationalUntilAnEcuReachesHeartbeatTimeout) {
  auto vehicle = operational_vehicle();
  EXPECT_TRUE(vehicle.operational(start + 59ms));
  EXPECT_FALSE(vehicle.operational(start + 60ms));

  hear(vehicle, EcuId::safety, EcuState::operational, start + 50ms);
  hear(vehicle, EcuId::braking, EcuState::operational, start + 50ms);
  EXPECT_FALSE(vehicle.operational(start + 60ms));
}

TEST(VehicleStatus, NotOperationalIfAnEcuIsInAnotherState) {
  for (const auto state : {EcuState::starting, EcuState::safe_state}) {
    auto vehicle = operational_vehicle();
    hear(vehicle, EcuId::braking, state, start);
    EXPECT_FALSE(vehicle.operational(start));
  }
}

TEST(VehicleStatus, NotOperationalAfterSafeStateRequest) {
  auto vehicle = operational_vehicle();
  vehicle.on_frame(
      encode(SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}), start);
  EXPECT_FALSE(vehicle.operational(start));
}

TEST(VehicleStatus, NotOperationalIfAnEcuWasNotHeard) {
  cli::VehicleStatus vehicle;
  hear(vehicle, EcuId::safety, EcuState::operational, start);
  hear(vehicle, EcuId::braking, EcuState::operational, start);
  EXPECT_FALSE(vehicle.operational(start));
}

TEST(VehicleStatus, PrintsEveryEcuAndTheRequest) {
  cli::VehicleStatus vehicle;
  hear(vehicle, EcuId::safety, EcuState::safe_state, start + 88ms);
  hear(vehicle, EcuId::propulsion, EcuState::operational, start);
  vehicle.on_frame(encode(SafeStateRequest{.kind = SafetyFaultKind::startup_timeout, .ecu = EcuId::braking}),
                   start);

  EXPECT_EQ(print(vehicle, start + 100ms),
            "ECU         STATE        LAST HEARTBEAT\n"
            "safety      safe state   12 ms ago\n"
            "braking     unknown      none heard\n"
            "propulsion  operational  100 ms ago\n"
            "Safe state requested: braking startup timeout\n");
}

TEST(VehicleStatus, NamesAnUnknownEcuByNumber) {
  cli::VehicleStatus vehicle;
  vehicle.on_frame(encode(SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId{9}}),
                   start);

  EXPECT_NE(print(vehicle, start).find("Safe state requested: ECU 9 heartbeat timeout\n"), std::string::npos);
}

}  // namespace
