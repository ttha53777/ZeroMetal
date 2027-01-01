# Roadmap

Milestones 1 to 3 are implemented and part of version 0.1.0. Milestone 4 has begun.

## Milestone 1: detect a lost controller

**Outcome:** killing the braking ECU process causes the safety ECU to detect the loss and publish a
simulated safe-state request.

### Scope

- Three executables: propulsion, braking, safety. The topology is compiled in.
- `zerometal boot` runs the system in the foreground until interrupted or `--duration` elapses.
- `--fault crash:<ecu>@<time>` sends `SIGKILL`; `--fault mute:<ecu>@<time>` drops that ECU's
  outgoing frames while the process keeps running.
- `zerometal status` listens to the bus and reports the last heartbeat and state of each ECU.

Deferred: YAML configuration (it needs a parser dependency), control of an already running system,
`inspect`, `trace`, record and replay.

### Protocol and timing

| CAN ID  | Message              | Sender     |
|---------|----------------------|------------|
| `0x010` | Safe-state request   | safety     |
| `0x101` | Heartbeat            | safety     |
| `0x102` | Heartbeat            | braking    |
| `0x103` | Heartbeat            | propulsion |

Milestone 2 adds heartbeats of other ECUs, `0x100` + id, and sensor values, `0x200` + sensor number. A sensor
value has five bytes: a signed 32-bit number, highest byte first, and a counter.

Lower identifiers win arbitration on a physical bus. The payloads of heartbeats and requests are two bytes. A heartbeat carries
the sender's state (0 starting, 1 operational, 2 safe state) and a sequence counter. A request carries
the kind of fault (0 startup timeout, 1 heartbeat timeout) and the number of the ECU at fault, and is
repeated every control cycle.

Initial targets: control period 10 ms, heartbeat period 20 ms,
heartbeat timeout 60 ms, startup timeout 500 ms.

### Safety states

```mermaid
stateDiagram-v2
    [*] --> Init
    Init --> Nominal: all ECUs alive
    Init --> SafeStateRequested: startup timeout
    Nominal --> SafeStateRequested: heartbeat timeout
    SafeStateRequested --> SafeStateRequested: latched until restart
```

An ECU is alive while its last heartbeat is more recent than the heartbeat timeout. One that falls
silent during startup must be heard again before the state becomes nominal. A timeout expires when
the elapsed time reaches it, and a late heartbeat does not undo it. A pause of the monitoring ECU itself
counts for at most 15 ms.

### Work in order

1. CAN frame type, transport interface and in-memory transport, with unit tests.
2. Clock interface, simulated clock and safety state machine, with unit tests for every transition
   and the timeout boundaries.
3. SocketCAN transport with an RAII socket, and a `vcan` integration test.
4. ECU SDK: periodic loop, heartbeat, clean shutdown on `SIGTERM`; then the three executables.
5. Runtime: `fork` and `exec` (`posix_spawn` cannot request a parent-death signal), reaping with
   `waitpid`, shutdown with escalation to `SIGKILL`, no orphaned children if the runtime dies.
6. `boot` and `status`, then crash and mute faults.
7. End-to-end test of the milestone outcome, run in CI on `vcan`.
8. Measurements (below).

If the day runs short, items 1 to 7 are the milestone and measurements follow.

### Acceptance

Checked by `tests/integration/milestone_test.cpp`, except for the sanitizer runs, which are CI jobs.

- The crash and mute scenarios both end in a safe-state request.
- A fault-free run of at least 30 seconds produces no request.
- Unit tests pass under AddressSanitizer, UndefinedBehaviorSanitizer and ThreadSanitizer.
- No child processes remain after shutdown.

### Measurements

Results and method are in [measurements.md](measurements.md). Each reported with p50, p99, maximum, sample count, kernel, hardware or VM and build type:

- Message latency: send timestamp to receive on the peer, same host monotonic clock.
- Scheduling jitter: actual wake time minus scheduled wake time.
- Fault detection latency: fault injection to safe-state request.

## Milestone 2: configurable scenarios

Done: delayed, dropped and malformed frames (see
[architecture](architecture.md#fault-injection)); vehicle configuration files (see
[configuration](configuration.md)); custom controllers by path, except for the safety ECU; deadline
violations, as the fault `overrun`; stale values (see [architecture](architecture.md#stale-values)).

`inspect`, `fault` and `shutdown` control a running system (see [architecture](architecture.md#control)).

## Milestone 3: observability and replay

Done: recording and tracing of frames (see [architecture](architecture.md#recording-and-tracing)); structured
event log (see [architecture](architecture.md#event-log)); execution timing (see
[architecture](architecture.md#execution-timing)); deterministic replay
of one ECU at a time (see [architecture](architecture.md#replay)).

## Milestone 4: effects on the vehicle

Done: a plant with a driver and simple brake, motor and motion models, so that a fault has a stopping distance (see
[architecture](architecture.md#driving)); checks that decide whether a run passed (see
[configuration](configuration.md#checks)).
