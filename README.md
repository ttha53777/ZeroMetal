# ZeroMetal

**When one computer in a car fails, the others have to notice and react safely. That is hard to test.**

If the brake controller goes silent, every other controller has a fraction of a second to notice and react safely.
Checking that they do usually takes a bench full of hardware that is scarce, shared and awkward to automate.

ZeroMetal makes it a test you can run on every commit. Each controller (ECU) runs as a real Linux process on a virtual
CAN bus. Crash one, delay its messages or freeze its sensor values, and get a timestamped record of how the rest of the
vehicle reacted.

## Example

Crash the rear brakes of a four-ECU vehicle two seconds into a run:

```bash
zerometal boot configs/split-brakes.json --events run.jsonl
```

Some of the events from one run:

```json
{"time":1798812749.311602,"event":"fault_injected","ecu":"rear-brakes","fault":"crash"}
{"time":1798812749.378833,"event":"safe_state_requested","ecu":"rear-brakes","cause":"heartbeat timeout"}
{"time":1798812749.382664,"event":"state_entered","ecu":"propulsion","state":"safe state"}
{"time":1798812749.382852,"event":"state_entered","ecu":"front-brakes","state":"safe state"}
```

Nobody told the safety ECU about the crash. It noticed 67 ms later because heartbeats stopped arriving, which is the
only way it could find out on a real bus.

What that means on the road depends on when it happens. In `configs/emergency-stop.json` the vehicle drives at 50 km/h
and the driver brakes as hard as possible. In a simple model of its motion it stops after 12.5 m, and after 23.8 m if the
rear brakes crash at that moment. The file requires 15 m, so the second run fails, as a test does, with exit status 1:

```
$ zerometal boot configs/emergency-stop.json --fault crash:rear-brakes@3s
...
zerometal: check stops-within=15m FAILED: the vehicle stopped 23.822 m after the driver braked
```

[Driving](docs/architecture.md#driving) has more cases and the limits of the model.

## What it does

- **Seven faults**, planned or injected into a running vehicle: crash, silence, stuck values, dropped, malformed and
  delayed frames, and control cycles that overrun their deadline.
- **Your own controllers**, written in C++ against a small SDK and added to a vehicle in a
  [JSON file](docs/configuration.md). See the [cruise control example](examples/custom-controller/README.md).
- **Programs that do not know ZeroMetal**, such as a CANopen node: a gateway connects any Linux program that uses SocketCAN
  to the bus and injects [faults](docs/configuration.md#programs-that-do-not-know-zerometal) into what it sends. The
  [CANopen example](examples/canopen/README.md) tests whether an unmodified node notices that another is gone.
- **Pass or fail**: [checks](docs/configuration.md#checks) on the time to the safe state, the stopping distance, the
  absence of false alarms or any frame on the bus decide the exit status of a run, so a CI job can run a scenario. If the
  machine stalled, a failure is reported as inconclusive.
- **Control of a live run** from another shell: `status`, `inspect`, `fault` and `shutdown`.
- **Recordings** in the `candump` format, which can-utils can read and replay, and an event log as JSON Lines on the same
  clock.
- **Exact replay** of one controller on everything it received in an earlier run. A failure that depended on timing
  becomes a test that repeats, also in a debugger.
- **Timing** of every control cycle: how late it starts and how long it takes, as percentiles per ECU.

## How it works

```mermaid
flowchart LR
    CLI[zerometal boot] -- starts, supervises, injects faults --> S[Safety ECU] & B[Braking ECU] & P[Propulsion ECU] & C[Your ECU]
    S & B & P & C <--> BUS[(Virtual CAN bus)]
```

Some decisions behind it:

- **Real process isolation.** An ECU that crashes cannot corrupt another, and killing its process stands in for
  losing power. If the runtime itself is killed, the kernel stops its ECUs.
- **The same controller code, live and simulated.** Controllers see only a transport and the time they are given. They
  run on SocketCAN in real time, or in one process with a simulated clock, where tests repeat exactly.
- **Faults are invisible to controllers.** Frame faults are injected below the controller, in the transport.
- **Tolerant of pauses.** Virtual machines stall. The time between two control cycles counts only up to a limit towards
  a timeout, so an ECU that was paused once does not mistake its own absence for the silence of the others.
- **Measured, not assumed.** In three runs of 200 crashes each, the median time to detect one was about 62 ms and the
  99th percentile about 80 ms, with a 60 ms timeout. That was on one virtual machine;
  [measurements](docs/measurements.md) has the method, the outliers and the limits.

It is written in C++20. CI builds with GCC and Clang on x86-64 and ARM64, runs the tests under the address, undefined
behaviour and thread sanitizers, and runs whole vehicles on a virtual CAN bus. [Architecture](docs/architecture.md) covers the
design in depth.

## Try it

On Ubuntu 24.04:

```bash
sudo scripts/install-deps.sh
cmake --workflow --preset debug          # configure, build, test
sudo apt-get install -y "linux-modules-extra-$(uname -r)"   # virtual CAN, which cloud and VM kernels lack
sudo scripts/setup-vcan.sh               # create vcan0
export PATH="$PWD/build/Linux/debug/bin:$PATH"

zerometal boot                           # runs until Ctrl-C
zerometal status                         # in another shell, with the same PATH, like the following
zerometal fault braking drop=30%
zerometal trace --duration 1s            # print every frame with its meaning
zerometal shutdown
```

On macOS, use the provided Linux VM: Docker Desktop has no CAN support, but can build and run the other tests.
[Development](docs/development.md) explains both.

## Status and limits

Early development: interfaces can still change. See the
[changelog](CHANGELOG.md) and the [roadmap](docs/roadmap.md).

- The models of brakes, motor and motion are simple and not validated. They compare scenarios, and do not predict the
  stopping distance of a real vehicle.
- Linux gives no hard real-time guarantee, and drivers, peripherals and electrical behaviour are not simulated. Testing
  on the target hardware is still needed.
- ZeroMetal is a test tool. It is not certified and must not control a vehicle.

[Contributing](CONTRIBUTING.md) · [MIT license](LICENSE)
