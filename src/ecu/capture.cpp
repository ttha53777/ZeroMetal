#include "zerometal/capture.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <istream>
#include <ostream>
#include <utility>

#include "zerometal/can_log.hpp"

namespace zerometal {
namespace {

constexpr std::string_view version_key = "zerometal-capture";
constexpr std::string_view version = "1";

constexpr std::array frame_uses{FrameUse::received, FrameUse::sent, FrameUse::refused};

std::string format_time(TimePoint time) { return std::to_string(time.time_since_epoch().count()); }

std::optional<TimePoint> parse_time(std::string_view text) {
  Duration::rep count{};
  const auto* const end = text.data() + text.size();
  const auto [parsed_to, error] = std::from_chars(text.data(), end, count);
  return error == std::errc{} && parsed_to == end ? std::optional{TimePoint{Duration{count}}} : std::nullopt;
}

}  // namespace

std::string_view to_string(FrameUse use) noexcept {
  switch (use) {
    case FrameUse::received:
      return "received";
    case FrameUse::sent:
      return "sent";
    case FrameUse::refused:
      return "refused";
  }
  return "invalid";
}

CapturingTransport::CapturingTransport(Transport& transport, std::ostream& out, const CaptureHeader& header)
    : transport_{&transport}, out_{&out} {
  const auto has_line_end = [](const std::string& text) { return text.find('\n') != std::string::npos; };
  if (has_line_end(header.program) || std::ranges::any_of(header.arguments, has_line_end)) {
    throw std::invalid_argument{"cannot capture an ECU with a line end in its program or arguments"};
  }
  write(version_key, version);
  write("program", header.program);
  for (const auto& argument : header.arguments) {
    write("argument", argument);
  }
  write("start", format_time(header.start));
}

void CapturingTransport::begin_cycle(TimePoint now) { write("cycle", format_time(now)); }

void CapturingTransport::end_cycle() { write("end", ""); }

bool CapturingTransport::send(const CanFrame& frame) {
  const bool sent = transport_->send(frame);
  write(to_string(sent ? FrameUse::sent : FrameUse::refused), format_frame(frame));
  return sent;
}

std::optional<CanFrame> CapturingTransport::receive() {
  auto frame = transport_->receive();
  if (frame) {
    write(to_string(FrameUse::received), format_frame(*frame));
  }
  return frame;
}

void CapturingTransport::write(std::string_view key, std::string_view value) {
  std::string line{key};
  if (!value.empty()) {
    line.append(" ").append(value);
  }
  *out_ << line.append("\n") << std::flush;
}

CaptureReader::CaptureReader(std::istream& in) : in_{&in} {
  const auto first = read_line();
  if (!first || first->key != version_key || first->value != version) {
    throw CaptureError{"not a capture that this version can read"};
  }
  auto line = read_line();
  if (!line || line->key != "program") {
    fail();
  }
  header_.program = std::move(line->value);
  for (line = read_line(); line && line->key == "argument"; line = read_line()) {
    header_.arguments.push_back(std::move(line->value));
  }
  const auto start = line && line->key == "start" ? parse_time(line->value) : std::nullopt;
  if (!start) {
    fail();
  }
  header_.start = *start;
}

std::optional<CapturedCycle> CaptureReader::next() {
  auto line = read_line();
  if (!line) {
    return std::nullopt;
  }
  const auto time = line->key == "cycle" ? parse_time(line->value) : std::nullopt;
  if (!time) {
    fail();
  }
  CapturedCycle cycle{.time = *time, .frames = {}, .complete = false};
  for (line = read_line(); line; line = read_line()) {
    if (line->key == "end" && line->value.empty()) {
      cycle.complete = true;
      break;
    }
    const auto* const use = std::ranges::find(frame_uses, line->key, to_string);
    const auto frame = parse_frame(line->value);
    if (use == frame_uses.end() || !frame) {
      fail();
    }
    cycle.frames.push_back({.use = *use, .frame = *frame});
  }
  return cycle;
}

std::optional<CaptureReader::Line> CaptureReader::read_line() {
  std::string text;
  if (!std::getline(*in_, text) || in_->eof()) {
    return std::nullopt;
  }
  ++line_number_;
  const auto space = std::min(text.find(' '), text.size());
  return Line{.key = text.substr(0, space), .value = text.substr(std::min(space + 1, text.size()))};
}

void CaptureReader::fail() const {
  throw CaptureError{"malformed capture at line " + std::to_string(line_number_)};
}

}  // namespace zerometal
