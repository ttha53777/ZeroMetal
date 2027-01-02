# Vehicle configuration files

`zerometal boot <file>` runs the vehicle described in a JSON file, and `zerometal status <file>` shows its
state. Without a file, both use the built-in vehicle, which [configs/default.json](../configs/default.json)
spells out.

[configs/split-brakes.json](../configs/split-brakes.json) has two braking ECUs and loses one of them:

```json
{
  "ecus": [
    { "name": "safety", "id": 1, "controller": "safety" },
    { "name": "front-brakes", "id": 2, "controller": "braking" },
    { "name": "rear-brakes", "id": 3, "controller": "braking" },
    { "name": "propulsion", "id": 4, "controller": "propulsion" }
  ],
  "duration": "5s",
  "faults": ["crash:rear-brakes@2s"],
  "checks": ["safe-state-within=150ms"]
}
```

[configs/emergency-stop.json](../configs/emergency-stop.json) has a vehicle that [drives and brakes](architecture.md#driving).

## Keys

Every key of the outer object is optional. What is left out has the same value as without a file.

| Key                  | Value                                                                 | Default  |
|----------------------|-----------------------------------------------------------------------|----------|
| `interface`          | CAN interface to use                                                  | `vcan0`  |
| `ecus`               | The ECUs, in the order they are started; replaces the built-in ones   | safety, braking and propulsion |
| `timeouts.startup`   | Time allowed from the start of an ECU until it has heard its peers    | `500ms`  |
| `timeouts.heartbeat` | Silence after which a peer counts as lost; more than the 20 ms between heartbeats | `60ms` |
| `duration`           | `boot` stops after this long                                          | until interrupted |
| `faults`             | Faults to inject, written as for [`--fault`](architecture.md#fault-injection) | none |
| `checks`             | What must be true of the run, see [below](#checks)                    | none     |

Times are strings with a whole number and a unit, `ms` or `s`.

Each entry of `ecus` needs a `name` and exactly one of `controller`, `program`, `command` and `external`. With the first two it
needs an `id`, and with `command` an `interface`; `external` needs at least one of these:

| Key          | Value                                                                            |
|--------------|----------------------------------------------------------------------------------|
| `name`       | Identifies the ECU in faults and output: up to 32 letters, digits, `-` or `_`    |
| `id`         | 1 to 255. Its heartbeats have the CAN identifier `0x100` + `id`                  |
| `controller` | A bundled controller: `safety`, `braking`, `propulsion` or [`plant`](architecture.md#driving) |
| `program`    | The path of a [custom program](#custom-programs), relative to the file           |
| `command`    | The path, relative to the file, and the arguments of [any program](#programs-that-do-not-know-zerometal) |
| `external`   | `true` for an [external ECU](#external-ecus), which `boot` does not start         |
| `interface`  | The CAN interface of this ECU alone, with `command` or `external`                 |

Names, ids and interfaces must be unique. If any ECU has an `id`, exactly one has the controller `safety`, and there is at least
one other with an `id`. The safety ECU watches all the others that have one, and each of them watches the safety ECU.

A short heartbeat timeout detects a loss sooner but leaves less room for scheduling delays; see
[measurements.md](measurements.md) for the jitter on one machine.

## Checks

A check turns a run into a test: `boot` exits with status 1 if one fails.

| Check                         | Passes if                                                                |
|-------------------------------|--------------------------------------------------------------------------|
| `safe-state-within=<time>`    | Every ECU entered its safe state at most this long after the first fault |
| `stops-within=<distance>`     | The vehicle stopped at most this far from where the driver began to brake |
| `stays-operational`           | Every ECU became operational, and none entered its safe state or ended   |

`zerometal boot --check <check>` adds one to those in the file. Each kind can be given once, and
`safe-state-within` and `stays-operational` exclude each other. A distance is in metres with up to three decimals, such
as `12.5m`.

- `safe-state-within` fails if no fault was injected, or if an ECU entered its safe state before the first fault, as
  the run then did not test what it was meant to. It expects nothing of an ECU that ended within the time, such as
  the one that crashed, or of the [plant](architecture.md#driving).
- `stops-within` needs a plant. It passes if the vehicle stopped before the driver braked, as it does when an earlier
  fault leads to the safe state.
- `safe-state-within` and `stays-operational` are refused if an ECU has no `id`, as its state is not known.
- States come from the reports of the ECUs, which `ecu_main` sends. A [custom program](#custom-programs) that does not
  use it reports none, so both checks of states fail.

The checks are evaluated when the run ends, before the ECUs are stopped. `boot` prints each result with what it
observed, and the [event log](architecture.md#event-log) has them as `check_evaluated`.

### In continuous integration

A GitHub Actions job on `ubuntu-24.04` can run a scenario once ZeroMetal is built, as in
[ci.yml](../.github/workflows/ci.yml):

```yaml
- run: sudo scripts/setup-vcan.sh
- run: build/Linux/release/bin/zerometal boot configs/split-brakes.json --events run.jsonl
```

Shared machines pause. A pause longer than the heartbeat timeout can look like a lost ECU, and one that is shorter
still adds to every measured time. Choose limits with room for that, use a longer `timeouts.heartbeat` if the scenario allows
it, and look at the event log before you blame the controller. A limit that only just passes measures the machine.

## Custom programs

[examples/custom-controller](../examples/custom-controller/README.md) has a complete one. The simplest way to
write one is to implement `Controller` and call `ecu_main`, which does all of the following. A program that
does not use them must:

- accept `<can-interface>` followed by `--id`, `--name`, `--startup-timeout`, `--heartbeat-timeout`, one
  `--monitor` per ECU it is to watch, and `--fault` for each fault other than a crash;
- accept `--control-fd` with the number of a socket, which it may ignore. `zerometal fault` and the missed
  deadlines in `zerometal inspect` then do not work for it;
- accept `--capture` with a file, if `boot` is given that option. It may ignore it, but then
  [replay](architecture.md#replay) does not work for it;
- send a heartbeat with its `id` more often than the heartbeat timeout, in the format given in the
  [roadmap](roadmap.md#protocol-and-timing);
- exit with status 0 on `SIGTERM`. It is killed if it has not ended after one second.

It starts in the directory in which `boot` was run. Like the bundled ECUs, it is not restarted if it ends.
`boot` runs the program with your permissions, so use only configuration files that you trust.

A custom program cannot replace the safety ECU, and cannot be given further arguments.

## Programs that do not know ZeroMetal

An ECU with a `command` is any Linux program that uses SocketCAN, started with exactly the arguments given. This vehicle has two
nodes of [CANopenLinux](https://github.com/CANopenNode/CANopenLinux), the second of which falls silent:

```json
{
  "interface": "vcan0",
  "ecus": [
    { "name": "monitor", "interface": "vcan1", "command": ["canopend", "vcan1", "-i", "1", "-s", "monitor-"] },
    { "name": "drive",   "interface": "vcan2", "command": ["canopend", "vcan2", "-i", "2", "-s", "drive-"] }
  ],
  "duration": "5s",
  "faults": ["mute:drive@2s"]
}
```

Each has a CAN interface of its own, which the program must be told in its arguments unless it knows it. Create them first, with
`sudo scripts/setup-vcan.sh vcan1` and so on. `boot` starts a gateway for each, which forwards everything between that interface
and the bus, here `vcan0`. Recordings, `trace` and the other ECUs see the bus. To see what a program itself sends, before
faults, use `zerometal trace --interface vcan1`.

- All [faults](architecture.md#fault-injection) work except `overrun`. They affect every identifier that the program sends. `freeze`
  also repeats its heartbeats, unless it has an `id`. Times count from the start of the gateway, just before that of the ECUs.
- The path is not searched for in `PATH`. The program starts in the directory in which `boot` was run, with an empty standard input. It is
  asked to stop with `SIGTERM`, which may end it, and killed after one second.
- Give it an `id` only if it sends [heartbeats of ZeroMetal](roadmap.md#protocol-and-timing). The safety ECU then watches it.
- Identifiers of other protocols can mean something else to ZeroMetal: `0x101` to `0x1FF` are heartbeats and `0x010` is a safe-state
  request. That matters only if the vehicle also has ECUs with an `id`; the identifiers must then not overlap.
- Nothing else may send on these interfaces. `boot` listens for 100 ms and refuses to start if it hears something.

The run fails, whatever the checks say, if it cannot be trusted:

- A gateway ended early or lost a frame, because a queue was full.
- The program sent extended, remote or CAN FD frames. They are not supported and are not forwarded.
- The program never sent a frame.

There are no checks on the frames of such programs yet. Look at a recording, or at the exit status of a program.

## External ECUs

An ECU with `"external": true` runs somewhere else, such as on a board connected to the CAN interface. `boot` does not
start or stop it. The other ECUs treat it as any other: the safety ECU requests a safe state if it is silent.

[configs/external-brakes.json](../configs/external-brakes.json) has external brakes. Without a board, a process can stand
in for it. Start the vehicle:

```bash
zerometal boot configs/external-brakes.json
```

Then, in another shell within 30 s, start the brakes. Killing them with `kill -9` is like cutting their power:

```bash
zerometal-braking vcan0 --id 2 --name brakes --monitor 1
```

What is different for an external ECU:

- If it has an `id`, it must send heartbeats with it, in the format given in the [roadmap](roadmap.md#protocol-and-timing), more
  often than the heartbeat timeout.
- It must be heard within `timeouts.startup`. Choose one that leaves time to switch it on. It can also run
  before `boot` starts, if it waits that long for the safety ECU.
- Faults can be injected into it only if it has an `interface` of its own, for example `can0` while the bus is `vcan0`. A gateway
  then forwards, as [above](#programs-that-do-not-know-zerometal). It cannot be crashed. Without an interface, faults can only be
  injected into the ECUs around it.
- Its state is the one in its heartbeats, so the event log and [checks](#checks) know it up to one heartbeat period
  late. There is no `ecu_started`, `ecu_ended`, timing or [capture](architecture.md#replay) of it.
- It does not affect the exit status of `boot`, except through checks. `boot` ends when every ECU that it started has.

The safety ECU cannot be external. This was tested with processes on a virtual interface, not yet with a board. A
physical interface must be configured and up before `boot` starts, which `setup-vcan.sh` does not do. Do not use a vehicle
with a [plant](architecture.md#driving) on one, as the simulated physical signals would be sent on the real bus. Use
only a bench setup, never the network of a vehicle that can move.

## Options and errors

`--interface` and `--duration` take precedence over the file. `--fault` and `--check` add to the
faults and checks in the file.

A file with a mistake is rejected before anything starts, with exit status 2 and a message that says where
it is. Unknown and repeated keys are mistakes. Standard JSON has no comments, and none are accepted.

`trace` uses only `interface` and `ecus`. `status` uses only `interface`, `ecus` and `timeouts.heartbeat` from the file. It cannot tell which file a
running vehicle was started with: given another one, it shows the wrong names. ECUs that were heard but are
not in the file are listed by number and do not affect the exit status.
