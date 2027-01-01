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
  cli::VehicleStatus vehicle{cli::built_in_vehicle()};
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
  cli::VehicleStatus vehicle{cli::built_in_vehicle()};
  hear(vehicle, EcuId::safety, EcuState::operational, start);
  hear(vehicle, EcuId::braking, EcuState::operational, start);
  EXPECT_FALSE(vehicle.operational(start));
}

TEST(VehicleStatus, PrintsEveryEcuAndTheRequest) {
  cli::VehicleStatus vehicle{cli::built_in_vehicle()};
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

TEST(VehicleStatus, UsesTheConfiguredVehicle) {
  cli::VehicleStatus vehicle{
      {.ecus = {{.name = "s", .id = EcuId{7}, .controller = "safety", .program = ""},
                {.name = "a-rather-long-name", .id = EcuId{8}, .controller = "braking", .program = ""}},
       .timeouts = {.startup = 1s, .heartbeat = 200ms}}};
  hear(vehicle, EcuId{7}, EcuState::operational, start);
  hear(vehicle, EcuId{8}, EcuState::operational, start);
  hear(vehicle, EcuId{2}, EcuState::starting, start);

  // An ECU that is not part of the vehicle is listed but does not count.
  EXPECT_TRUE(vehicle.operational(start + 199ms));
  EXPECT_FALSE(vehicle.operational(start + 200ms));
  EXPECT_EQ(print(vehicle, start + 5ms),
            "ECU                 STATE        LAST HEARTBEAT\n"
            "s                   operational  5 ms ago\n"
            "a-rather-long-name  operational  5 ms ago\n"
            "ECU 2               starting     5 ms ago\n");
}

TEST(VehicleStatus, NamesAnUnknownEcuByNumber) {
  cli::VehicleStatus vehicle{cli::built_in_vehicle()};
  vehicle.on_frame(encode(SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId{9}}),
                   start);

  EXPECT_NE(print(vehicle, start).find("Safe state requested: ECU 9 heartbeat timeout\n"), std::string::npos);
}

}  // namespace
