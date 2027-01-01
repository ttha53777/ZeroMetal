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

Each entry of `ecus` needs all of:

| Key          | Value                                                                            |
|--------------|----------------------------------------------------------------------------------|
| `name`       | Identifies the ECU in faults and output: up to 32 letters, digits, `-` or `_`    |
| `id`         | 1 to 255. Its heartbeats have the CAN identifier `0x100` + `id`                  |
| `controller` | The program to run: `safety`, `braking` or `propulsion`                          |

Names and ids must be unique. Exactly one ECU has the controller `safety`, and there is at least one other.
The safety ECU watches all the others, and each of them watches the safety ECU.

A short heartbeat timeout detects a loss sooner but leaves less room for scheduling delays; see
[measurements.md](measurements.md) for the jitter on one machine.

## Options and errors

`--interface` and `--duration` take precedence over the file. `--fault` adds to the faults in the file.

A file with a mistake is rejected before anything starts, with exit status 2 and a message that says where
it is. Unknown and repeated keys are mistakes. Standard JSON has no comments, and none are accepted.

`status` uses only `interface`, `ecus` and `timeouts.heartbeat` from the file. It cannot tell which file a
running vehicle was started with: given another one, it shows the wrong names. ECUs that were heard but are
not in the file are listed by number and do not affect the exit status.
