# 0006: A gateway per program, to test software that does not know ZeroMetal

Status: accepted. Of the [steps](#steps), the first two are implemented.

## Context

Faults of the network are injected inside the process that sends, by a decorator in the SDK. Programs that do not use the
SDK can take part only as [custom programs](../configuration.md#custom-programs) that follow ZeroMetal's command line and
heartbeat format, and the faults of the network do not work for them. Few programs that somebody wants to test are like that.

An [experiment](../../experiments/canopen/README.md) showed that frames can be forwarded between two virtual interfaces
and faults injected on the way: two unmodified CANopen nodes reacted to them, and the test found a real delay in one.

**Goal:** the silence and crash scenarios of that experiment, as a vehicle file and one `zerometal boot` command, without
scripts.

**Not a goal:** arbitration, bus load, error frames and bus-off, which virtual interfaces do not have either.

## Decision

### In the vehicle file

```json
{
  "interface": "vcan0",
  "ecus": [
    { "name": "monitor", "interface": "vcan1", "command": ["./canopend", "vcan1", "-i", "1", "-s", "monitor-"] },
    { "name": "drive",   "interface": "vcan2", "command": ["./canopend", "vcan2", "-i", "2", "-s", "drive-"] }
  ],
  "send": ["601#23161001FA000200@500ms", "602#2B17100064000000@500ms"],
  "duration": "5s",
  "faults": ["mute:drive@2s"],
  "checks": ["frame-within=081#3081@400ms"]
}
```

- `command` is a program with its arguments, passed on unchanged. The program must be given its interface in
  them, or know it. It is a fourth alternative to `controller`, `program` and `external`.
- `interface` in an ECU is its own interface. It is required with `command`, allowed with `external`, and must differ from
  all others. `external` ECUs that have one, such as a board on `can0`, can then have faults of the network too.
- `id` becomes optional for these two. Having one means that the ECU sends ZeroMetal heartbeats and that the safety ECU
  watches it.
- The safety ECU becomes optional if no ECU has an `id`.
- `send` puts single frames on the bus at a time, for programs that are configured over it. Answers are not awaited.

Interfaces must exist, as today. `boot` names those that are missing, with the command that creates them. Creating them
would need privileges that `boot` does not have and should not ask for.

### One gateway process per interface

```mermaid
flowchart LR
    M[monitor] --- V1[(vcan1)] --- G1[gateway] --- HUB[(vcan0, the bus)]
    D[drive] --- V2[(vcan2)] --- G2[gateway, mutes drive] --- HUB
    S[ECUs that use the SDK] --- HUB
    HUB --- R[recorder, checks]
```

A new executable, `zerometal-gateway <own interface> <bus> --name <ecu>`, forwards in both directions and applies faults to what
comes from its ECU. `vcan0` remains the bus that everybody shares. Recording, `trace`, the event log and ECUs that use
the SDK therefore work as before, and see what really reached the others.

It speaks the protocol of ECUs on its standard input, so planned faults are arguments, `zerometal fault` is a message, and the
time of a fault is a report. The supervisor only has to address the gateway in place of the ECU. `crash` still goes to the
program itself, and `overrun` is refused, as only the SDK can do that.

Order of a run:

1. Start the gateways in a `Runtime` of their own, and wait until each reports that it listens. Otherwise the
   first frames of a program could be lost.
2. Start the ECUs, in a second `Runtime`.
3. At the end, stop the ECUs first and the gateways last.

If a gateway ends early, the run fails, as the cause of anything seen afterwards is unknown.

### Results that can be trusted

Three rules come from what went wrong in the experiment.

**A run in which the machine stalled is inconclusive, not failed.** Of 200 scenario runs, four failed; at least three of them
because the virtual machine stood still for about half a second. `boot` measures how late its own loop wakes up. If that
exceeds 50 ms at any time and a check fails, the result is `inconclusive` and the exit status 3, so that a CI job can repeat
the run. Checks that passed stay passed. The event log gets `machine_stalled` with the duration, in every run.

This does not notice a stall of only one program, and it can excuse a real failure that happens together with a stall. It can
never turn a failure into a pass.

Added with the second step: tests showed that the clock of a virtual machine can be set back by 0.1 s during a run. Times come from
this clock, so that could turn a late reaction into a pass. `boot` compares it with the monotonic clock, and if it was set, checks of
times are `inconclusive`, also those that seem to pass. The event log gets `clock_changed`.

**Nothing is lost silently.** The gateway reports frames that it cannot forward: a full queue, or a kind that `CanFrame`
does not represent, which are extended, remote and CAN FD frames. Either makes the run fail with an explanation. Today
`SocketCanTransport` ignores such frames, and a test of a J1939 device would pass without testing anything.

**A silent program is not a healthy one.** The run fails if a program with a `command` never sent a frame.

### Checks on any frame

| Check                            | Passes if                                                                   |
|----------------------------------|-----------------------------------------------------------------------------|
| `frame-within=<pattern>@<time>`  | A matching frame appears at most this long after the first fault, and none before it |
| `no-frame=<pattern>`             | No matching frame appears in the whole run                                  |

A pattern is an identifier and optionally the first data bytes, in the notation of can-utils: `081#3081`. Both can be given
more than once. The time counts from the fault and not from the last heartbeat, which ZeroMetal does not know for a foreign
protocol; the limit has to allow for that.

### ZeroMetal's own identifiers

- The gateway exempts nothing from faults. The exemption from `0x700` on is for the plant, which does not use one.
- Frames of other protocols can look like ZeroMetal's: a CANopen process data object of two bytes, `0x180` + node, can be
  read as a heartbeat. `boot` therefore interprets heartbeats only from ids in the vehicle file, and safe-state requests only
  if there is a safety ECU. A file that mixes both kinds of ECU is allowed, but the identifiers must not overlap, which
  ZeroMetal cannot check.
- Without ids, the test for a second vehicle before the start becomes: refuse if there is any traffic on the bus.

## Alternatives

- **Forward inside `boot`.** No process to supervise, but its loop runs every 10 ms, so it needs a thread, and a fault in
  the gateway would take the supervisor with it.
- **One gateway for all.** Fewer processes, but faults, reports and random choices would need an address. Per ECU, all of it
  exists.
- **The kernel's CAN gateway (`cangw`).** Fast, but needs privileges, and has no delay or random loss.
- **`LD_PRELOAD` to inject faults in the program.** Needs no second interface, but fails for static programs and
  those that do not use the C library, and cannot reach a board.
- **A network namespace per program**, so that each can find its interface under the same name. Useful for programs with a
  fixed name, but needs privileges. It can be added without changing the file format.

## Consequences

- A frame between two programs passes two gateways. The added delay has to be measured; `SocketCanTransport` gets a way to
  wait for a frame, as the experiment looked for one every 0.2 ms.
- Programs under test get `/dev/null` as standard input in place of the control socket, and ending by `SIGTERM` when asked to stop
  counts as clean.
- There are no states, timing or replay of these programs. Checks of states are refused if they would cover one.
- A virtual bus delivers every frame at once. A reaction that is in time here can be late on a real bus under load.

## Steps

Each is usable and goes into `main` on its own.

1. **Gateway:** the executable, `command` and `interface`, all faults of the network except `overrun`, loss and stalls reported.
   *Done when* `mute` and `crash` of a CANopenLinux node, started from a vehicle file, show the emergency in the recording, and
   the added delay is in [measurements.md](../measurements.md).
2. **Verdict:** `send`, the two checks, exit status 3. *Done when* the silence, crash and healthy scenarios run from
   vehicle files in CI against CANopenLinux at a fixed commit, pass with a working monitor, and fail if its heartbeat consumer is
   not configured.
3. **Faults that end:** `mute:drive@2s-3s`, to test recovery. Frames that a delay still holds are sent, before newer ones.
4. **Extended identifiers**, which J1939 and DroneCAN need, when somebody wants to test such a device.

Steps 1 and 2 together are what can be announced.

## Decided against, for now

- **`boot` repeats an inconclusive run itself.** That can hide a program that fails now and then. A CI job can repeat it.
- **A stall excuses only a check that misses its limit by less than the stall.** This would excuse fewer real failures, but is harder
  to explain than a fixed limit.
- **Programs that only listen.** They need a key in the file, which can come when somebody wants to test one.
