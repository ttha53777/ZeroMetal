# Changelog

Versions follow [Semantic Versioning](https://semver.org). Before 1.0.0, any minor version can change the command
line, the file formats and the SDK.

## Unreleased

- A `plant` controller simulates a driver who brakes and the motion of the vehicle. The braking and propulsion ECUs turn
  the driver's demands into forces, and bring the vehicle to a stop in the safe state. `configs/emergency-stop.json`
  uses it.
- `boot` prints the distance in which the vehicle stopped. The event log has `driver_braked` and `vehicle_stopped`.
- Checks such as `stops-within=15m`, in the vehicle file or as `boot --check`, make `boot` exit with status 1 if the
  vehicle did not react as required. The event log has `check_evaluated`. `configs/split-brakes.json` and
  `configs/emergency-stop.json` have one each.
- An ECU with `"external": true` in the vehicle file runs outside ZeroMetal, such as on a board connected to the CAN
  interface. `boot` does not start it, and takes its state from its heartbeats. `configs/external-brakes.json` has one.
- An ECU with a `command` in the vehicle file is any program, which need not know ZeroMetal. It has a CAN `interface` of its
  own, and a gateway, `zerometal-gateway`, forwards between it and the bus and injects faults. An external ECU can
  have an `interface` too, and then faults. `id` is optional for both, and a vehicle without ids needs no safety ECU.
- A run fails if a gateway lost a frame, got one of a kind that is not supported, or never got one from a program.
- The checks `frame-within=081#3081@400ms` and `no-frame=081#3081` are about any frame on the bus, and `send` in the vehicle file or
  `boot --send` puts frames on it, such as to configure a program. `examples/canopen` tests two CANopen nodes with them.
- `boot` exits with status 3 instead of 1 if a check did not pass, but the machine stalled for more than 50 ms or its clock was set.
- The event log has `frames_forwarded`, and `machine_stalled` if `boot` itself did not run for more than 50 ms.
- CAN identifiers from `0x700` on are reserved for physical signals, which faults do not affect.
  `FaultyTransport` takes another limit, for networks that use these identifiers.

## 0.1.0 - 2027-01-01

The first release. ZeroMetal runs the controllers of a vehicle as Linux processes on a virtual CAN bus, breaks them on
purpose and records how the others react.

### Running a vehicle

- `boot` starts and supervises the ECUs. Safety, braking and propulsion ECUs exchange heartbeats and enter a
  simulated safe state when one is lost.
- JSON files describe vehicles with other ECUs, timeouts and faults.
- `status`, `inspect`, `fault` and `shutdown` act on a running vehicle from another shell.

### Faults

- `crash`, `mute`, `freeze`, `drop`, `malform`, `delay` and `overrun`, planned or injected during a run.

### Custom controllers

- A C++20 SDK with the periodic loop, heartbeats, loss detection, detection of stale values and fault injection. A
  controller runs live on SocketCAN or in one process on a simulated clock.
- An example with a speed sensor and a cruise control, built as a separate project.

### Observing and repeating a run

- `boot --record` writes every frame in the format of `candump`, and `trace` prints frames with their meaning.
- `boot --events` logs faults, state changes, missed deadlines, requests and exits as JSON Lines.
- The start delay and duration of control cycles, as percentiles per ECU.
- `boot --capture` and `replay` run one controller again on exactly what it received, and compare what it sends.

### Known limitations

- Running a vehicle needs Linux with SocketCAN. It is tested on Ubuntu 24.04, on x86-64 and ARM64. On macOS, use the
  provided virtual machine; only the portable code builds natively.
- There is no hard real-time guarantee. If the machine pauses for longer than a timeout, a vehicle can enter its safe
  state without a fault.
- The bundled ECUs do not model brakes or motors.
- Classic CAN frames with 11-bit identifiers only.
- There are no binary packages; build from source.
- ZeroMetal is a test tool. It is not certified and must not control a vehicle.
