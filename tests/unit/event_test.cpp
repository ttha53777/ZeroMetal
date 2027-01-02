#include "event.hpp"

#include <gtest/gtest.h>

#include <chrono>

#include "zerometal/can_log.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;
using cli::format_event;

constexpr LogTime time{1436509052249713us};

TEST(FormatEvent, DescribesEcusWithAGateway) {
  EXPECT_EQ(
      format_event({.time = time,
                    .ecu = "app",
                    .content = cli::EcuStarted{.id = {}, .program = "/bin/a", .process = 42}}),
      R"({"time":1436509052.249713,"event":"ecu_started","ecu":"app","program":"/bin/a","process":42})");
  EXPECT_EQ(
      format_event({.time = time,
                    .ecu = "app",
                    .content = ForwardedFrames{.from_ecu = 1, .to_ecu = 2, .lost = 3, .unsupported = 4}}),
      R"({"time":1436509052.249713,"event":"frames_forwarded","ecu":"app","from_ecu":1,"to_ecu":2,"lost":3,)"
      R"("unsupported":4})");
  EXPECT_EQ(format_event({.time = time, .ecu = "", .content = cli::MachineStalled{203456us}}),
            R"({"time":1436509052.249713,"event":"machine_stalled","duration_ms":203})");
}

TEST(FormatEvent, HasOneFormPerEvent) {
  EXPECT_EQ(format_event({.time = time, .ecu = "", .content = cli::RunStarted{"vcan0"}}),
            R"({"time":1436509052.249713,"event":"run_started","interface":"vcan0"})");
  EXPECT_EQ(
      format_event({.time = time,
                    .ecu = "braking",
                    .content = cli::EcuStarted{.id = EcuId::braking, .program = "/bin/b", .process = 42}}),
      R"({"time":1436509052.249713,"event":"ecu_started","ecu":"braking","id":2,"program":"/bin/b","process":42})");
  EXPECT_EQ(format_event({.time = time, .ecu = "braking", .content = EcuState::safe_state}),
            R"({"time":1436509052.249713,"event":"state_entered","ecu":"braking","state":"safe state"})");
  EXPECT_EQ(format_event({.time = time,
                          .ecu = "braking",
                          .content = Fault{.kind = FaultKind::drop, .time = 2s, .percent = 30}}),
            R"({"time":1436509052.249713,"event":"fault_injected","ecu":"braking","fault":"drop=30%"})");
  EXPECT_EQ(
      format_event({.time = time, .ecu = "braking", .content = cli::DeadlinesMissed{.count = 2, .total = 9}}),
      R"({"time":1436509052.249713,"event":"deadlines_missed","ecu":"braking","count":2,"total":9})");
  EXPECT_EQ(
      format_event({.time = time,
                    .ecu = "braking",
                    .content = cli::SafeStateRequested{SafetyFaultKind::heartbeat_timeout}}),
      R"({"time":1436509052.249713,"event":"safe_state_requested","ecu":"braking","cause":"heartbeat timeout"})");
  EXPECT_EQ(
      format_event({.time = time, .ecu = "braking", .content = ExitStatus{.signaled = true, .value = 9}}),
      R"({"time":1436509052.249713,"event":"ecu_ended","ecu":"braking","signal":9})");
  EXPECT_EQ(
      format_event({.time = time, .ecu = "braking", .content = ExitStatus{.signaled = false, .value = 1}}),
      R"({"time":1436509052.249713,"event":"ecu_ended","ecu":"braking","status":1})");
  EXPECT_EQ(format_event({.time = time,
                          .ecu = "braking",
                          .content = CycleTiming{.cycles = 200,
                                                 .start_delay = {.p50 = 1us, .p99 = 2us, .max = 3us},
                                                 .duration = {.p50 = 4us, .p99 = 5us, .max = 6us}}}),
            R"({"time":1436509052.249713,"event":"cycles_timed","ecu":"braking","cycles":200,)"
            R"("start_delay_us":{"p50":1,"p99":2,"max":3},"duration_us":{"p50":4,"p99":5,"max":6}})");
  EXPECT_EQ(
      format_event(
          {.time = time, .ecu = "", .content = cli::DriverBraked{.speed = 13889, .distance = 41000}}),
      R"({"time":1436509052.249713,"event":"driver_braked","speed_mm_per_s":13889,"distance_mm":41000})");
  EXPECT_EQ(
      format_event({.time = time,
                    .ecu = "",
                    .content = cli::VehicleStopped{.distance = 53000, .braking_distance = 12000}}),
      R"({"time":1436509052.249713,"event":"vehicle_stopped","distance_mm":53000,"braking_distance_mm":12000})");
  EXPECT_EQ(format_event({.time = time,
                          .ecu = "",
                          .content = cli::VehicleStopped{.distance = 53000, .braking_distance = {}}}),
            R"({"time":1436509052.249713,"event":"vehicle_stopped","distance_mm":53000})");
  EXPECT_EQ(
      format_event(
          {.time = time,
           .ecu = "",
           .content =
               cli::CheckEvaluated{
                   .check = "stops-within=15m", .passed = false, .inconclusive = false, .detail = "no"}}),
      R"({"time":1436509052.249713,"event":"check_evaluated","check":"stops-within=15m","passed":false,"detail":"no"})");
  EXPECT_EQ(
      format_event(
          {.time = time,
           .ecu = "",
           .content =
               cli::CheckEvaluated{
                   .check = "stops-within=15m", .passed = false, .inconclusive = true, .detail = "no"}}),
      R"({"time":1436509052.249713,"event":"check_evaluated","check":"stops-within=15m","passed":false,"inconclusive":true,"detail":"no"})");
  EXPECT_EQ(format_event({.time = time, .ecu = "", .content = cli::ClockChanged{-120ms}}),
            R"({"time":1436509052.249713,"event":"clock_changed","change_ms":-120})");
  const auto frame = parse_frame("081#3081").value();
  EXPECT_EQ(format_event({.time = time, .ecu = "", .content = cli::FrameSent{frame}}),
            R"({"time":1436509052.249713,"event":"frame_sent","frame":"081#3081"})");
  EXPECT_EQ(
      format_event({.time = time,
                    .ecu = "",
                    .content = cli::FrameMatched{.pattern = parse_frame("081#").value(), .frame = frame}}),
      R"({"time":1436509052.249713,"event":"frame_matched","pattern":"081","frame":"081#3081"})");
  EXPECT_EQ(format_event({.time = time, .ecu = "", .content = cli::FramesMissed{7}}),
            R"({"time":1436509052.249713,"event":"frames_missed","count":7})");
  EXPECT_EQ(format_event({.time = time, .ecu = "", .content = cli::RunEnded{false}}),
            R"({"time":1436509052.249713,"event":"run_ended","clean":false})");
}

TEST(FormatEvent, WritesTheTimeWithSixDecimals) {
  EXPECT_EQ(format_event({.time = LogTime{1436509052000040us}, .ecu = "", .content = cli::RunEnded{true}}),
            R"({"time":1436509052.000040,"event":"run_ended","clean":true})");
}

TEST(FormatEvent, EscapesNames) {
  EXPECT_EQ(format_event({.time = time, .ecu = "a\"\n\xFF", .content = EcuState::starting}),
            "{\"time\":1436509052.249713,\"event\":\"state_entered\",\"ecu\":\"a\\\"\\n\xEF\xBF\xBD\","
            "\"state\":\"starting\"}");
}

}  // namespace
