#include "event.hpp"

#include <chrono>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

#include "checks.hpp"
#include "zerometal/can_log.hpp"

namespace zerometal::cli {
namespace {

using nlohmann::ordered_json;

/// Writes seconds since 1970 with six decimals.
std::string format_time(LogTime time) {
  constexpr int decimals = 6;
  const auto elapsed = time.time_since_epoch();
  const auto seconds = std::chrono::floor<std::chrono::seconds>(elapsed);
  std::ostringstream text;
  text << seconds.count() << '.' << std::setfill('0') << std::setw(decimals) << (elapsed - seconds).count();
  return text.str();
}

ordered_json to_json(const DurationSummary& summary) {
  return {{"p50", summary.p50.count()}, {"p99", summary.p99.count()}, {"max", summary.max.count()}};
}

/// Adds the name of an event and what is specific to it.
class Describer {
 public:
  Describer(const std::string& ecu, ordered_json& object) : ecu_{&ecu}, object_{&object} {}

  void operator()(const RunStarted& run) const {
    name("run_started");
    add("interface", run.interface);
  }
  void operator()(const EcuStarted& ecu) const {
    name("ecu_started");
    if (ecu.id) {
      add("id", static_cast<unsigned int>(*ecu.id));
    }
    add("program", ecu.program);
    add("process", ecu.process);
  }
  void operator()(EcuState state) const {
    name("state_entered");
    add("state", to_string(state));
  }
  void operator()(const Fault& fault) const {
    name("fault_injected");
    add("fault", format_fault_without_time(fault));
  }
  void operator()(const DeadlinesMissed& missed) const {
    name("deadlines_missed");
    add("count", missed.count);
    add("total", missed.total);
  }
  void operator()(const SafeStateRequested& request) const {
    name("safe_state_requested");
    add("cause", to_string(request.cause));
  }
  void operator()(const ExitStatus& exit) const {
    name("ecu_ended");
    add(exit.signaled ? "signal" : "status", exit.value);
  }
  void operator()(const CycleTiming& timing) const {
    name("cycles_timed");
    add("cycles", timing.cycles);
    add("start_delay_us", to_json(timing.start_delay));
    add("duration_us", to_json(timing.duration));
  }
  void operator()(const ForwardedFrames& frames) const {
    name("frames_forwarded");
    add("from_ecu", frames.from_ecu);
    add("to_ecu", frames.to_ecu);
    add("lost", frames.lost);
    add("unsupported", frames.unsupported);
  }
  void operator()(const DriverBraked& driver) const {
    name("driver_braked");
    add("speed_mm_per_s", driver.speed);
    add("distance_mm", driver.distance);
  }
  void operator()(const VehicleStopped& vehicle) const {
    name("vehicle_stopped");
    add("distance_mm", vehicle.distance);
    if (vehicle.braking_distance) {
      add("braking_distance_mm", *vehicle.braking_distance);
    }
  }
  void operator()(const FrameSent& sent) const {
    name("frame_sent");
    add("frame", format_frame(sent.frame));
  }
  void operator()(const FrameMatched& match) const {
    name("frame_matched");
    add("pattern", format_pattern(match.pattern));
    add("frame", format_frame(match.frame));
  }
  void operator()(const FramesMissed& missed) const {
    name("frames_missed");
    add("count", missed.count);
  }
  void operator()(const CheckEvaluated& result) const {
    name("check_evaluated");
    add("check", result.check);
    add("passed", result.passed);
    if (result.inconclusive) {
      add("inconclusive", true);
    }
    add("detail", result.detail);
  }
  void operator()(const MachineStalled& stall) const {
    name("machine_stalled");
    add("duration_ms", std::chrono::duration_cast<std::chrono::milliseconds>(stall.duration).count());
  }
  void operator()(const ClockChanged& clock) const {
    name("clock_changed");
    add("change_ms", std::chrono::duration_cast<std::chrono::milliseconds>(clock.change).count());
  }
  void operator()(const RunEnded& run) const {
    name("run_ended");
    add("clean", run.clean);
  }

 private:
  void name(const char* event) const {
    add("event", event);
    if (!ecu_->empty()) {
      add("ecu", *ecu_);
    }
  }
  template <typename Value>
  void add(const char* key, const Value& value) const {
    (*object_)[key] = value;
  }

  const std::string* ecu_;
  ordered_json* object_;
};

}  // namespace

std::string format_event(const Event& event) {
  ordered_json object;
  std::visit(Describer{event.ecu, object}, event.content);
  // The path of a program need not be valid UTF-8.
  const auto values = object.dump(-1, ' ', false, ordered_json::error_handler_t::replace);
  // The library would write the time with a varying number of decimals.
  return "{\"time\":" + format_time(event.time) + "," + values.substr(1);
}

}  // namespace zerometal::cli
