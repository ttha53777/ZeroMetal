#include "zerometal/simulated_clock.hpp"

#include <stdexcept>

namespace zerometal {

void SimulatedClock::advance(Duration step) {
  if (step < Duration::zero()) {
    throw std::invalid_argument{"SimulatedClock: time cannot move backwards"};
  }
  now_ += step;
}

}  // namespace zerometal
