# Architecture

This describes the intended design. The table below shows what exists today.

## Processes

The runtime launches each ECU as its own executable and supervises it. A crash or memory error in
one controller cannot corrupt another, and killing a process is a faithful stand-in for a controller
losing power. Custom controllers are added by building another executable against the SDK, without
changing the runtime.

Controllers share nothing except the network. The runtime never passes health information to the
safety ECU: the safety ECU learns of a failure the same way it would on a real bus, by not hearing
from a peer.

## Components

| Component     | Location             | Responsibility                                      | Status  |
|---------------|----------------------|-----------------------------------------------------|---------|
| Core          | `src/core`           | Version, shared value types, clock interface        | Version, CAN frame, clock interface, simulated clock |
| CLI           | `cli`                | Command-line front end                              | `--version`, `--help` |
| Transport     | `src/transport`      | Frame send and receive; in-memory and SocketCAN     | Implemented |
| ECU SDK       | `src/ecu`            | Lifecycle, periodic execution, heartbeats           | Planned |
| Safety        | `src/safety`         | Health monitoring and the safety state machine      | State machine only |
| Runtime       | `src/runtime`        | Process launch, supervision, shutdown               | Planned |
| Fault         | `src/fault`          | Scripted failures                                   | Planned |
| Observability | `src/observability`  | Structured events, traces, timing, recording        | Planned |

Directories are created when their first code lands.

## Dependencies between components

```mermaid
flowchart LR
    CLI --> Runtime --> Fault
    Runtime --> Observability
    ECU[ECU SDK] --> Transport --> Core
    ECU --> Observability --> Core
    Safety --> ECU
    Fault --> Transport
```

Controller logic depends on the transport interface, never on SocketCAN headers.

## Transport

The interface carries classic CAN frames (11-bit identifier, up to 8 bytes) with a bounded receive
queue and an explicit overflow count. CAN FD and extended identifiers are out of scope until a use
needs them. Sending and receiving never block. A full queue discards the newest frame, and a sender
does not receive its own frames. `dropped_count` is exact in both implementations; for SocketCAN it is
the kernel's per-socket drop counter. An interface that goes down is reported as an exception from
the next send or receive.

Communication faults are injected by a decorator that wraps another transport and drops,
delays or corrupts frames, so controller code is unaware of them.

## Time and determinism

Controllers obtain time from an injected clock. Live runs use `CLOCK_MONOTONIC` and absolute-deadline
sleeps, which avoids cumulative drift.

Determinism is only available in one configuration: controller logic in a single process, driven by
a simulated clock over the in-memory transport. Multi-process runs on Linux are subject to
scheduler variation, so they are tested with tolerances and measured, not assumed to repeat. Replay
feeds a recorded event sequence into the deterministic configuration.

## Safety supervision

The safety ECU is an ordinary ECU whose application is the health monitor and state machine. Its
state machine is a pure function of state, event and time, testable without processes or sockets. It lives in its own library, which depends only on core.
Because it can fail too, the other ECUs monitor its heartbeat and enter their own safe state when it
stops. This models the behaviour for testing; it is not a safety mechanism.

## Memory

Queues and buffers have fixed capacities set at startup. The periodic path should not allocate once
initialized. Nothing enforces this yet.
