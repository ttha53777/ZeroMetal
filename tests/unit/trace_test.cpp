#include "trace.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "cli.hpp"
#include "zerometal/protocol.hpp"

namespace {

using namespace zerometal;
using cli::describe_frame;

TEST(DescribeFrame, ExplainsEveryMessage) {
  const auto vehicle = cli::built_in_vehicle();

  EXPECT_EQ(describe_frame(
                encode(Heartbeat{.sender = EcuId::braking, .state = EcuState::operational, .sequence = 12}),
                vehicle),
            "braking     heartbeat 12, operational");
  EXPECT_EQ(describe_frame(
                encode(Heartbeat{.sender = EcuId{9}, .state = EcuState::safe_state, .sequence = 0}), vehicle),
            "ECU 9       heartbeat 0, safe state");
  EXPECT_EQ(describe_frame(
                encode(SafeStateRequest{.kind = SafetyFaultKind::heartbeat_timeout, .ecu = EcuId::braking}),
                vehicle),
            "safety      safe-state request, braking heartbeat timeout");
  EXPECT_EQ(describe_frame(encode(SensorValue{.sensor = 1, .value = -5, .counter = 255}), vehicle),
            "sensor 1    value -5, counter 255");
  EXPECT_EQ(describe_frame(encode(ActuatorCommand{.ecu = EcuId::braking, .force = -6000}), vehicle),
            "braking     force -6000 N");
  EXPECT_EQ(
      describe_frame(encode(VehicleMotion{.speed = 13889, .brake_demand = 1000, .distance = 41002}), vehicle),
      "vehicle     13.889 m/s, 41.002 m, brake demand 100.0%");
  EXPECT_EQ(
      describe_frame(CanFrame::create(0x02A, std::array{std::byte{0x0B}, std::byte{0xFF}}).value(), vehicle),
      "0x02A       data 0B FF");
  // A heartbeat that lost a byte is not one any more.
  EXPECT_EQ(describe_frame(CanFrame::create(0x102, std::array{std::byte{1}}).value(), vehicle),
            "0x102       data 01");
  EXPECT_EQ(describe_frame(CanFrame::create(0x7FF, {}).value(), vehicle), "0x7FF       no data");
}

class TraceRecordingTest : public ::testing::Test {
 protected:
  void TearDown() override { std::filesystem::remove(path_); }

  /// Writes the text to a file and runs `zerometal trace --from` on it.
  int trace(const std::string& text) {
    std::ofstream{path_} << text;
    const std::vector<std::string_view> args{"trace", "--from", path_};
    out_.str("");
    err_.str("");
    return cli::run(args, out_, err_);
  }

  [[nodiscard]] std::string out() const { return out_.str(); }
  [[nodiscard]] std::string err() const { return err_.str(); }
  [[nodiscard]] const std::string& path() const { return path_; }

 private:
  // ctest can run these tests at the same time, so each has its own file.
  std::string path_ = ::testing::TempDir() + "zerometal_trace_" +
                      ::testing::UnitTest::GetInstance()->current_test_info()->name() + ".log";
  std::ostringstream out_;
  std::ostringstream err_;
};

TEST_F(TraceRecordingTest, PrintsTimesSinceTheFirstFrame) {
  EXPECT_EQ(trace("(1436509052.999999) vcan0 101#0107\n(1436509053.010000) vcan0 010#0102\n"),
            cli::exit_success);
  EXPECT_EQ(out(),
            "    0.000000  safety      heartbeat 7, operational\n"
            "    0.010001  safety      safe-state request, braking heartbeat timeout\n");
  EXPECT_EQ(err(), "");
}

TEST_F(TraceRecordingTest, NamesTheLineThatIsWrong) {
  EXPECT_EQ(trace("(1.000000) vcan0 101#0107\n(1.000000) vcan0 12345678#01\n"), cli::exit_failure);
  EXPECT_EQ(err(),
            "zerometal: " + path() + ": line 2 is not a standard CAN frame in the log format of candump\n");
}

TEST_F(TraceRecordingTest, FailsWithoutFrames) {
  EXPECT_EQ(trace(""), cli::exit_failure);
  EXPECT_EQ(err(), "zerometal: " + path() + ": cannot be read or is empty\n");

  std::ostringstream out;
  std::ostringstream err;
  const std::string directory = ::testing::TempDir();
  EXPECT_EQ(cli::run(std::vector<std::string_view>{"trace", "--from", "missing.log"}, out, err),
            cli::exit_failure);
  EXPECT_EQ(cli::run(std::vector<std::string_view>{"trace", "--from", directory}, out, err),
            cli::exit_failure);
}

}  // namespace
