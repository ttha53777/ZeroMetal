#pragma once

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "zerometal/can_frame.hpp"
#include "zerometal/clock.hpp"
#include "zerometal/transport.hpp"

namespace zerometal {

/// A capture has everything that influenced a controller in a run, and the frames it sent, so that replay()
/// can repeat the run. It is a text file; docs/architecture.md describes the format.

struct CaptureHeader {
  std::string program;                 ///< The executable of the ECU.
  std::vector<std::string> arguments;  ///< Those that determine its EcuOptions.
  TimePoint start;                     ///< The time given to the ControllerFactory.

  friend bool operator==(const CaptureHeader&, const CaptureHeader&) = default;
};

enum class FrameUse : std::uint8_t {
  received,
  sent,
  refused,  ///< The controller tried to send it, but the network was congested.
};

[[nodiscard]] std::string_view to_string(FrameUse use) noexcept;

struct CapturedFrame {
  FrameUse use;
  CanFrame frame;

  friend bool operator==(const CapturedFrame&, const CapturedFrame&) = default;
};

struct CapturedCycle {
  TimePoint time;
  std::vector<CapturedFrame> frames;  ///< In the order of the calls to the transport.
  bool complete;                      ///< False for the last cycle if the ECU ended in the middle of it.

  friend bool operator==(const CapturedCycle&, const CapturedCycle&) = default;
};

/// Writes what passes between a controller and its transport. Every line is handed to the system at once, so
/// that the input that led to a crash is not lost.
///
/// Holds references: the other transport and the stream must outlive it. If writing fails, the stream is no
/// longer good(), but frames still pass.
class CapturingTransport final : public Transport {
 public:
  /// Throws std::invalid_argument if the program or an argument contains a line end.
  CapturingTransport(Transport& transport, std::ostream& out, const CaptureHeader& header);

  void begin_cycle(TimePoint now);
  void end_cycle();

  [[nodiscard]] bool send(const CanFrame& frame) override;
  [[nodiscard]] std::optional<CanFrame> receive() override;
  /// Not captured.
  [[nodiscard]] std::uint64_t dropped_count() const noexcept override { return transport_->dropped_count(); }

 private:
  void write(std::string_view key, std::string_view value);

  Transport* transport_;
  std::ostream* out_;
};

/// Says which line of a capture is wrong.
class CaptureError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Reads a capture one cycle at a time. Holds a reference to the stream.
class CaptureReader {
 public:
  /// Reads the header. Throws CaptureError if it is malformed.
  explicit CaptureReader(std::istream& in);

  [[nodiscard]] const CaptureHeader& header() const noexcept { return header_; }

  /// Returns nullopt at the end. Throws CaptureError if the cycle is malformed.
  [[nodiscard]] std::optional<CapturedCycle> next();

 private:
  struct Line {
    std::string key;
    std::string value;
  };

  /// Returns nullopt at the end. A last line without an end is one that was not written completely, and
  /// ignored.
  std::optional<Line> read_line();
  [[noreturn]] void fail() const;

  std::istream* in_;
  std::uint64_t line_number_ = 0;
  CaptureHeader header_;
};

}  // namespace zerometal
