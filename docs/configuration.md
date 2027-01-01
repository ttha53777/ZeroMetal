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
  "faults": ["crash:rear-brakes@2s"]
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

Times are strings with a whole number and a unit, `ms` or `s`.

Each entry of `ecus` needs a `name`, an `id` and either a `controller` or a `program`:

| Key          | Value                                                                            |
|--------------|----------------------------------------------------------------------------------|
| `name`       | Identifies the ECU in faults and output: up to 32 letters, digits, `-` or `_`    |
| `id`         | 1 to 255. Its heartbeats have the CAN identifier `0x100` + `id`                  |
| `controller` | A bundled controller: `safety`, `braking`, `propulsion` or [`plant`](architecture.md#driving) |
| `program`    | The path of a [custom program](#custom-programs), relative to the file           |

Names and ids must be unique. Exactly one ECU has the controller `safety`, and there is at least one other.
The safety ECU watches all the others, and each of them watches the safety ECU.

A short heartbeat timeout detects a loss sooner but leaves less room for scheduling delays; see
[measurements.md](measurements.md) for the jitter on one machine.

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

## Options and errors

`--interface` and `--duration` take precedence over the file. `--fault` adds to the faults in the file.

A file with a mistake is rejected before anything starts, with exit status 2 and a message that says where
it is. Unknown and repeated keys are mistakes. Standard JSON has no comments, and none are accepted.

`trace` uses only `interface` and `ecus`. `status` uses only `interface`, `ecus` and `timeouts.heartbeat` from the file. It cannot tell which file a
running vehicle was started with: given another one, it shows the wrong names. ECUs that were heard but are
not in the file are listed by number and do not affect the exit status.
