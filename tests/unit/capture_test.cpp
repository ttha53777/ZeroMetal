#include "zerometal/capture.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

#include "zerometal/can_log.hpp"
#include "zerometal/in_memory_transport.hpp"

namespace {

using namespace std::chrono_literals;
using namespace zerometal;

const CaptureHeader header{
    .program = "/opt/my ecu", .arguments = {"vcan0", "--id", "2"}, .start = TimePoint{5ns}};

const std::string header_text =
    "zerometal-capture 1\nprogram /opt/my ecu\nargument vcan0\nargument --id\nargument 2\nstart 5\n";

CanFrame frame(const std::string& text) { return parse_frame(text).value(); }

TEST(Capture, WritesWhatPassesAndPassesItOn) {
  InMemoryBus bus;
  InMemoryTransport peer{bus, 1};
  InMemoryTransport own{bus, 4};
  std::ostringstream out;
  CapturingTransport capture{own, out, header};
  ASSERT_TRUE(peer.send(frame("101#0102")));

  capture.begin_cycle(TimePoint{10ms});
  EXPECT_EQ(capture.receive(), frame("101#0102"));
  EXPECT_EQ(capture.receive(), std::nullopt);
  EXPECT_TRUE(capture.send(frame("102#")));
  capture.end_cycle();

  EXPECT_EQ(peer.receive(), frame("102#"));
  EXPECT_EQ(out.str(), header_text + "cycle 10000000\nreceived 101#0102\nsent 102#\nend\n");
}

TEST(Capture, CanBeReadBack) {
  std::istringstream in{header_text +
                        "cycle 10\nreceived 101#0102\nrefused 102#00\nsent 102#00\nend\ncycle 20\nend\n"};
  CaptureReader reader{in};
  EXPECT_EQ(reader.header(), header);
  EXPECT_EQ(reader.next(), (CapturedCycle{.time = TimePoint{10ns},
                                          .frames = {{.use = FrameUse::received, .frame = frame("101#0102")},
                                                     {.use = FrameUse::refused, .frame = frame("102#00")},
                                                     {.use = FrameUse::sent, .frame = frame("102#00")}},
                                          .complete = true}));
  EXPECT_EQ(reader.next(), (CapturedCycle{.time = TimePoint{20ns}, .frames = {}, .complete = true}));
  EXPECT_EQ(reader.next(), std::nullopt);
}

TEST(Capture, CanEndAnywhere) {
  std::istringstream in{header_text + "cycle 10\nreceived 101#0102\nsent 102"};
  CaptureReader reader{in};
  EXPECT_EQ(reader.next(), (CapturedCycle{.time = TimePoint{10ns},
                                          .frames = {{.use = FrameUse::received, .frame = frame("101#0102")}},
                                          .complete = false}));
  EXPECT_EQ(reader.next(), std::nullopt);
}

TEST(Capture, RejectsMalformedHeaders) {
  for (const std::string text :
       {"", "zerometal-capture 1", "zerometal-capture 2\nprogram a\nstart 1\n",
        "zerometal-capture 1\nstart 1\n", "zerometal-capture 1\nprogram a\n",
        "zerometal-capture 1\nprogram a\nstart soon\n", "zerometal-capture 1\nprogram a\ncycle 1\n"}) {
    std::istringstream in{text};
    EXPECT_THROW(CaptureReader{in}, CaptureError) << text;
  }
}

TEST(Capture, SaysWhichLineIsMalformed) {
  for (const std::string text : {"end\n", "cycle\n", "cycle 1x\n"}) {
    std::istringstream in{header_text + text};
    CaptureReader reader{in};
    EXPECT_THROW(static_cast<void>(reader.next()), CaptureError) << text;
  }
  for (const std::string text : {"cycle 2\n", "lost 101#00\n", "sent\n", "sent 101\n", "end 1\n"}) {
    std::istringstream in{std::string{header_text}.append("cycle 1\n").append(text)};
    CaptureReader reader{in};
    try {
      static_cast<void>(reader.next());
      ADD_FAILURE() << text;
    } catch (const CaptureError& error) {
      EXPECT_STREQ(error.what(), "malformed capture at line 8") << text;
    }
  }
}

TEST(Capture, RejectsLineEndsInTheHeader) {
  InMemoryBus bus;
  InMemoryTransport transport{bus, 1};
  std::ostringstream out;
  EXPECT_THROW((CapturingTransport{transport, out, {.program = "a\nb", .arguments = {}, .start = {}}}),
               std::invalid_argument);
  EXPECT_THROW((CapturingTransport{transport, out, {.program = "a", .arguments = {"\n"}, .start = {}}}),
               std::invalid_argument);
}

}  // namespace
