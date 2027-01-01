# ZeroMetal

Real controllers. Virtual hardware.

ZeroMetal is a development and testing environment for distributed embedded systems that needs no
physical hardware. It is initially aimed at automotive electronic control units (ECUs).

**Status: early development.** Three virtual ECUs (braking, propulsion, safety) run as separate
processes on a virtual CAN bus and exchange heartbeats. When one is lost, the others enter a simulated
safe state. `zerometal boot` runs them and `zerometal status` shows their state. `boot`
can also inject faults: an ECU that crashes, falls silent or misses its deadlines, and frames
that are lost, malformed, late or out of date. A
[JSON file](docs/configuration.md) can describe a vehicle with other ECUs, timeouts and faults, including
[ECUs of your own](examples/custom-controller/README.md). The braking and propulsion ECUs do not model an actuator. Timing on one virtual machine is reported in
[docs/measurements.md](docs/measurements.md). The [roadmap](docs/roadmap.md) describes what comes next.

## Problem

Software for a braking or propulsion controller only shows many of its failure modes when it runs
next to other controllers on a shared network: a peer stops responding, a message arrives late, a
sensor value goes stale. Reproducing these on a bench needs hardware that is scarce, shared between
developers and awkward to use in CI.

Running each controller as a Linux process on a virtual CAN bus makes the same scenarios available
on a laptop and on a CI runner, where they can be scripted and repeated. It does not replace testing
on the target hardware: timing, drivers, peripherals and electrical behaviour are not reproduced.

## Intended architecture

```mermaid
flowchart TB
    CLI[zerometal CLI] --> RT[Runtime: launches and supervises processes]
    RT --> P[Propulsion ECU]
    RT --> B[Braking ECU]
    RT --> S[Safety ECU]
    P <--> BUS[(Virtual CAN bus)]
    B <--> BUS
    S <--> BUS
```

Controllers are separate processes written against a small ECU SDK, and reach the network only
through a transport interface (SocketCAN, or in-memory for unit tests). See
[docs/architecture.md](docs/architecture.md).

## Build and test

With Docker (macOS or Linux):

```bash
scripts/dev.sh cmake --workflow --preset debug                        # configure, build, test
scripts/dev.sh ./build/Linux/debug/bin/zerometal --version
scripts/dev.sh scripts/check.sh                                       # everything CI checks except vcan
```

On Linux without Docker (Ubuntu 24.04):

```bash
sudo scripts/install-deps.sh
cmake --workflow --preset debug
./build/Linux/debug/bin/zerometal --version
```

With a virtual CAN interface (Linux only):

```bash
sudo scripts/setup-vcan.sh                                            # creates vcan0
./build/Linux/debug/bin/zerometal boot                                # runs until Ctrl-C
./build/Linux/debug/bin/zerometal status                              # in another shell
./build/Linux/debug/bin/zerometal fault braking crash                 # the others enter their safe state
./build/Linux/debug/bin/zerometal shutdown
./build/Linux/debug/bin/zerometal boot --duration 2s --fault crash:braking@1s
./build/Linux/debug/bin/zerometal boot configs/split-brakes.json     # four ECUs, one of which crashes
./build/Linux/debug/bin/zerometal boot --duration 2s --record run.log # write every frame to a file
./build/Linux/debug/bin/zerometal trace --from run.log                # print it with its meaning
./build/Linux/debug/bin/zerometal boot --duration 2s --fault crash:braking@1s --events run.jsonl # log what happens
```

The first configure downloads GoogleTest and nlohmann/json. Other presets are `release`, `asan-ubsan`, `tsan` and
`tidy`. See [docs/development.md](docs/development.md) for details, including how to run the ECUs and the Linux VM needed
for virtual CAN on macOS.

## Known limitations

- Docker Desktop's Linux kernel is built without CAN support. SocketCAN work on macOS needs a Linux
  VM; a [Lima configuration](scripts/lima/zerometal-dev.yaml) is provided.
- ZeroMetal targets a general-purpose Linux kernel and makes no hard real-time guarantee.
- It is a simulation and test tool. It is not certified and must not control a vehicle.
- Native macOS builds are limited to the portable code. AddressSanitizer and ThreadSanitizer are
  supported on Linux only.

## Roadmap

1. Three virtual ECUs on a virtual CAN bus, heartbeat monitoring, a safety state machine and
   process-kill fault injection.
2. Configuration-driven topologies, more fault types and control of a running system.
3. Tracing, scenario recording and deterministic replay.

Details are in [docs/roadmap.md](docs/roadmap.md).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

[MIT](LICENSE)
