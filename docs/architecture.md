# Architecture

This describes the intended design. The table below shows what exists today.

## Processes

The runtime launches each ECU as its own executable and supervises it. A crash or memory error in
one controller cannot corrupt another, and killing a process is a faithful stand-in for a controller
losing power. Custom controllers are added by building another executable against the SDK, without
changing the runtime, and are added to a vehicle in its
[configuration file](configuration.md#custom-programs).

Controllers share nothing except the network. The runtime never passes health information to the
safety ECU: the safety ECU learns of a failure the same way it would on a real bus, by not hearing
from a peer.

No ECU outlives the runtime. A normal shutdown sends `SIGTERM`, then `SIGKILL` to ECUs that do not stop
in time. If the runtime itself is killed, the kernel kills its ECUs (`PR_SET_PDEATHSIG`). ECUs run in
their own process groups, so Ctrl-C reaches only the runtime, which then stops them. The runtime does
not restart an ECU that ends.

## Components

| Component     | Location             | Responsibility                                      | Status  |
|---------------|----------------------|-----------------------------------------------------|---------|
| Core          | `src/core`           | Version, shared value types, clock interface        | Version, CAN frame, clock interface, simulated clock |
| CLI           | `cli`                | Command-line front end                              | `boot` with fault injection, `status`, configuration files, control of a running `boot`, recording and tracing, event log, replay |
| Transport     | `src/transport`      | Frame send and receive; in-memory and SocketCAN     | Implemented |
| ECU SDK       | `src/ecu`            | Messages, periodic execution, heartbeats, process entry point | Implemented |
| Bundled ECUs  | `ecus`               | Braking, propulsion, safety and plant controllers and executables | Implemented |
| Safety        | `src/safety`         | Health monitoring and the safety state machine      | Implemented |
| Gateway       | `gateway`            | Connects a program or board that does not know ZeroMetal, and injects its faults | Implemented; see [0006](design-decisions/0006-gateway.md) |
| Runtime       | `src/runtime`        | Process launch, supervision, shutdown               | Implemented |
| Fault         | `src/fault`          | Fault descriptions; transport decorator that injects communication faults | Implemented |
| Observability | `src/observability`  | Percentiles of cycle times in fixed memory | Implemented; recording, tracing and the event log are in `cli`, `src/transport` and `src/ecu` |

Directories are created when their first code lands.

## Dependencies between components

```mermaid
flowchart LR
    CLI --> Runtime
    CLI --> ECUs
    Runtime --> Observability
    ECU[ECU SDK] --> Transport --> Core
    ECU --> Observability --> Core
    ECUs[Bundled ECUs] --> ECU
    ECU --> Fault --> Transport
    ECUs --> Safety --> Core
```

Controller logic depends on the transport interface, never on SocketCAN headers.

The CLI depends on the bundled ECUs only for the built-in vehicle and the names of the controllers. It is
also the only user of the JSON library; the ECUs receive their configuration as arguments.

## Command line

`zerometal boot` starts the ECUs of the built-in vehicle, or of the one in a
[configuration file](configuration.md). The bundled executables must be in the
same directory as `zerometal`.
It runs in the foreground until Ctrl-C, `SIGTERM`, `--duration` or the end of every ECU. It reports an
ECU that ends but keeps the others running. Its exit status is 0 only if every ECU ran until it was
asked to stop and then stopped cleanly. An injected crash does not count as a failure, and entering the
safe state does not affect it. [Checks](configuration.md#checks) make the exit status depend on how the vehicle reacted:
1 if one failed, or 3 if the run is [inconclusive](configuration.md#inconclusive-runs).

`zerometal status` needs no connection to `boot`. It listens to the bus for 200 ms without sending, and
prints the last state and heartbeat heard from each ECU and any safe-state request. Its exit status is
0 only if every ECU of the vehicle is operational and heard within the heartbeat timeout, with no safe state
requested.

`zerometal inspect`, `fault` and `shutdown` act on a running `boot`; see [Control](#control).

Two vehicles on one interface cannot be told apart, and the second would hide the loss of an ECU in the
first. `boot` therefore listens for 100 ms and refuses to start if it hears a heartbeat, except from an
[external ECU](configuration.md#external-ecus) of its own vehicle. Two `boot`
commands started at the same moment can still miss each other; use an interface per vehicle.

## Control

| Command                          | Effect                                                                    |
|----------------------------------|---------------------------------------------------------------------------|
| `zerometal inspect <ecu>`        | Prints the process of the ECU, its missed deadlines, [cycle times](#execution-timing) and faults |
| `zerometal fault <ecu> <fault>`  | Injects a fault at once, written as below but without a time: `drop=30%`  |
| `zerometal shutdown`             | Stops the vehicle, and returns when every ECU has stopped                 |

They act on the vehicle that the same user runs with `boot` on the interface given by `--interface`, by default
`vcan0`, also if that `boot` got its interface from a file. They exit with status 1 if there is none or if the
request fails.

`boot` listens on a Unix socket, `/tmp/zerometal-<user id>/<interface>.sock`, in a directory that only this user
can access. Control traffic therefore stays off the vehicle's network, where it would change what is being
tested. If the socket cannot be created, `boot` says so and runs without it. The socket of a `boot` that was
killed is replaced by the next one.

Between `boot` and each ECU there is another socket, which is the ECU's standard input. Faults travel one way,
and the other way the ECU reports what happens in it and how many deadlines it has missed and how long its cycles take, the last two at least
about twice a second. This is for the person
running the test only: `boot` does not pass it on to other ECUs. An ECU reads the socket once per cycle, so one that
hangs does not take on new faults, except for `crash`. A success of `zerometal fault` means that the fault was
sent, not that the ECU acted on it; the [event log](#event-log) shows when it did. A fault that was injected cannot be removed, but one of the same kind
replaces it.

The state of an ECU is not part of `inspect`; `zerometal status` learns it from the network, as another ECU would.

## Recording and tracing

`zerometal boot --record <file>` writes every frame on the bus to a file, from before the first ECU starts until
after the last has stopped. `zerometal trace` prints frames with their meaning as they arrive, and
`zerometal trace --from <file>` does the same for a recording:

```
    0.513201  braking     heartbeat 25, operational
    0.569922  safety      safe-state request, braking heartbeat timeout
```

Both `trace` commands accept a [configuration file](configuration.md), from which they take the names of the ECUs.
Times count from the first frame printed.

A recording is a text file in the format that `candump -l` writes, one frame per line:
`(1436509052.249713) vcan0 123#DEADBEEF`. Tools from can-utils such as `canplayer` read it, and `trace` reads logs
made by `candump`. The times are those at which the kernel received the frames, so they do not depend on when `boot`
reads them. They are in real time, and jump if the system clock is set.

Lines are in the order in which the frames reached the recorder. Two ECUs that send at the same moment from different
processors can appear a microsecond out of order, and a second recorder may see them the other way round. `candump`
behaves the same.

What a recording does not contain:

- Faults, state changes inside an ECU and missed deadlines. Only their effects on the bus are visible. The
  [event log](#event-log) has them.
- Extended, remote, error and CAN FD frames, which ZeroMetal does not support. `trace` stops at such a line.
- Frames that arrive while the queue of the socket is full. `boot` and `trace` report how many were lost.

An existing file is never overwritten. If writing fails during a run, for example because the disk is full, the run
continues without the recording and `boot` exits with status 1.

## Event log

`zerometal boot --events <file>` writes what happens in a run to a new file, as
[JSON Lines](https://jsonlines.org): one object per line.

```json
{"time":1798810674.713561,"event":"fault_injected","ecu":"braking","fault":"crash"}
{"time":1798810674.724043,"event":"ecu_ended","ecu":"braking","signal":9}
{"time":1798810674.767212,"event":"safe_state_requested","ecu":"braking","cause":"heartbeat timeout"}
{"time":1798810674.768031,"event":"state_entered","ecu":"propulsion","state":"safe state"}
```

Every event has a `time`, in seconds since 1970, and a name, `event`. Those that concern one ECU also have its
name, `ecu`.

| Event                  | Other values       | Meaning and time                                                |
|------------------------|--------------------|-----------------------------------------------------------------|
| `run_started`          | `interface`        | `boot` is about to start the ECUs                               |
| `ecu_started`          | `id` if it has one, `program`, `process` | The same moment; `process` is the process identifier    |
| `state_entered`        | `state`            | An ECU is `starting`, `operational` or in its `safe state`      |
| `fault_injected`       | `fault`            | A fault took effect, such as `drop=30%`                         |
| `deadlines_missed`     | `count`, `total`   | `count` more since the last such event, `total` since the start |
| `safe_state_requested` | `cause`            | `ecu` is the one at fault. The time is that of the frame on the bus |
| `ecu_ended`            | `signal` or `status` | The process ended. The time is when `boot` noticed            |
| `frames_forwarded`     | `from_ecu`, `to_ecu`, `lost`, `unsupported` | What the gateway of an ECU has handled in the whole run. Logged at its end |
| `machine_stalled`      | `duration_ms`      | `boot` did not run for this long, more than 50 ms, and the ECUs probably did not either. The time is when it ran again |
| `clock_changed`        | `change_ms`        | The system clock was set by this much, so times before and after it cannot be compared |
| `driver_braked`        | `speed_mm_per_s`, `distance_mm` | The [driver](#driving) began to brake                |
| `vehicle_stopped`      | `distance_mm`, `braking_distance_mm` | The vehicle stands. The second value, since the driver began to brake, is missing if that was not before |
| `cycles_timed`         | `cycles`, `start_delay_us`, `duration_us` | The [timing](#execution-timing) of an ECU that ended, as it last reported it. Follows `ecu_ended` |
| `frame_sent`           | `frame`            | `boot` [put a frame on the bus](configuration.md#sending-frames) |
| `frame_matched`        | `pattern`, `frame` | The first frame on the bus that matches the pattern of a [check](configuration.md#checks) |
| `frames_missed`        | `count`            | `boot` was too slow to see these frames on the bus. The ECUs may have got them |
| `check_evaluated`      | `check`, `passed`, `inconclusive`, `detail` | The result of a [check](configuration.md#checks), just before the ECUs are stopped. `inconclusive` is `true` or missing |
| `run_ended`            | `clean`            | `true` if every ECU ran until it was asked to stop, or was crashed on purpose |

The state of an [external ECU](configuration.md#external-ecus) is taken from its heartbeats, with the time of the frame. For
all others, state changes, missed deadlines, timing and every fault but `crash` are reported by the ECU itself, with the time at which
they happened there, over the socket described under [Control](#control). An ECU reports missed deadlines at most ten
times a second, so the time of `deadlines_missed` can be up to 100 ms after the last of them. What an ECU wanted to
report while it was killed is lost, as is what it reports while `boot` does not run for so long that the socket is
full.

The times come from the same clock as those of a recording, so events and frames can be compared. The file is written
about every 10 ms, sorted within each write. An event can still follow a slightly later one; sort by `time` if the
order matters. A file without `run_ended` is from a run in which `boot` was killed.

As with a recording, an existing file is never overwritten, and if writing fails the run continues without the log and
`boot` exits with status 1.

## Execution timing

Each ECU measures every control cycle and reports the 50th and 99th percentile and the maximum since its start.
`zerometal inspect` shows them for a running vehicle, and the event log has them for each ECU once it has ended:

```
Cycles:            354
Start delay:       p50 1.343 ms, p99 2.943 ms, max 13.448 ms
Duration:          p50 0.018 ms, p99 0.143 ms, max 0.293 ms
```

- **Start delay** is how late a cycle started. After an overrun it counts from the latest start time that had passed,
  because those before it are skipped and appear as missed deadlines.
- **Duration** is the time from the start of a cycle until its work was done: reading frames, control and sending, plus the
  time added by the fault `overrun`. It is elapsed time, so it includes time in which the ECU was ready but another
  process had the processor. It does not include the measurement and reporting themselves, or sending frames held by a
  `delay` fault between cycles.

Percentiles come from a histogram of fixed size, so that an ECU can run for any time without using more memory. They
are up to 1/16 too high, never too low; the maximum is exact. An ECU reports about twice a second, so the numbers for one
that was killed can lack its last half second. They describe this machine, not an ECU on real hardware.

## Replay

`zerometal boot --capture <directory>` lets every ECU write down what it receives, when its cycles run and what it sends,
each to `<name>.capture` in a new directory. `zerometal replay <capture>` then runs the same controller again on exactly
that input, without a network and without waiting:

```
$ zerometal replay run/propulsion.capture
    0.020271  propulsion operational
    2.070708  propulsion safe state
propulsion: same as the capture in all 501 cycles, with 894 frames received and 251 sent
```

The controller is given the recorded times, to the nanosecond, and the frames in the cycles in which it read them. A
controller that follows the rules of the SDK, and so takes the time only from its arguments, therefore sends exactly the
same frames each time. `replay` compares every one. It stops at the first difference, shows it, and exits with
status 1. This is useful to:

- repeat a failure that depended on the timing of one run, also in a debugger:
  `gdb --args zerometal-braking --replay run/braking.capture`;
- check whether a changed controller still does the same: rebuild it, or name another build with `--program <path>`;
- find out that a controller depends on something else, such as a clock or random numbers.

If a controller crashes, the input of its last cycle is in the capture, and the replay crashes too.

One ECU is replayed at a time. The others do not react to what it does differently, so nothing after the first
difference would be meaningful. To see how the vehicle behaves with a changed controller, run it with `boot`.

Faults are not repeated, because they are not part of the controller: they act on its frames after these are captured.
What they did to the other ECUs is in the captures of those, and a slow cycle is in the recorded times.

The plant computes with floating-point numbers, so a build with another compiler or processor can round differently, and
its replay can then differ in the last digit. The other bundled controllers use whole numbers only.

A file made with `--record` cannot be replayed. It says when frames were on the bus, but not in which cycle an ECU
read them or when that cycle ran.

A capture is a text file, with frames written as in a recording and times in nanoseconds of the monotonic clock:

```
zerometal-capture 1
program /opt/zerometal/bin/zerometal-braking
argument vcan0
argument --id
argument 2
start 2071000000
cycle 2071004125
received 101#0000
sent 102#0000
end
```

`refused` in place of `sent` marks a frame that the network did not accept. `replay` runs the program named in the
capture with your permissions, so use only captures that you trust. Writing a capture takes time in the control cycle,
a few system calls each; leave it out when measuring. An existing directory is never overwritten. If writing
fails, the ECU continues without the capture and exits with status 1. ECUs that do not use the SDK have no capture.

## Transport

The interface carries classic CAN frames (11-bit identifier, up to 8 bytes) with a bounded receive
queue and an explicit overflow count. CAN FD and extended identifiers are out of scope until a use
needs them. Sending and receiving never block. A full queue discards the newest frame, and a sender
does not receive its own frames. `dropped_count` is exact in both implementations; for SocketCAN it is
the kernel's per-socket drop counter. An interface that goes down is reported as an exception from
the next send or receive.

## Fault injection

`zerometal boot --fault <fault>` injects a fault into one ECU at a time after the start. It lasts until the
end of the run. The option can be repeated, and faults of different kinds on one ECU combine.

| Fault                             | Effect                                                        |
|-----------------------------------|---------------------------------------------------------------|
| `crash:<ecu>@<time>`              | Kills the process with `SIGKILL`, up to about 10 ms late on an idle machine |
| `mute:<ecu>@<time>`               | Discards every frame it sends                                 |
| `freeze:<ecu>@<time>`             | Repeats old data in every frame except heartbeats             |
| `drop:<ecu>@<time>=<percent>%`    | Discards that share of the frames it sends, chosen at random  |
| `malform:<ecu>@<time>=<percent>%` | Removes the last data byte from that share of the frames      |
| `delay:<ecu>@<time>=<duration>`   | Sends every frame that much later, in the same order          |
| `overrun:<ecu>@<time>=<duration>` | Makes every control cycle take that much longer               |

Except for `crash` and `overrun`, faults affect only outgoing frames: the process keeps running and receiving. `ecu_main` wraps the
SocketCAN transport in a decorator, `FaultyTransport`, so controller code is unaware of the fault. `boot`
passes these faults to the ECU as `--fault` arguments, whose times count from the start of that process. An
ECU that is slow to start therefore injects its fault later, and not at all if the run ends first.

Random choices come from a generator with a fixed seed per ECU, so the n-th frame after a fault meets the
same fate in every run. Repeating a run therefore does not try other patterns of loss. The run as a whole
still varies, because scheduling does.

`malform` models a faulty sender. It does not model corruption on the wire, which the checksum of a real CAN
controller would detect. Up to 1024 delayed frames are held per ECU; beyond that the ECU sees a congested
network. Frames still held when the ECU stops are lost.

`freeze` models an ECU that is alive but whose values are stuck, counter included: for each CAN identifier, the
data of the first frame after the fault is sent again and again. The built-in vehicle exchanges no values, so it
has no effect there.

`overrun` adds the time at the end of each cycle, after the heartbeat, without using the processor, so the other
ECUs are not slowed down. With the 10 ms control period a cycle then takes about as long as the overrun, or
10 ms if that is longer. The ECU reads received frames, and sends frames held by a `delay`, only between
cycles. An overrun longer than the run models a controller that hangs; it still stops when asked to.

What the bundled ECUs notice follows from their 20 ms heartbeat period and default 60 ms timeout:

- A single lost or malformed heartbeat is tolerated. Two in a row leave a gap of 60 ms, which may or may not
  reach the timeout depending on jitter; three in a row do.
- A delay is noticed only when it begins, if the gap it opens reaches the timeout. Depending on where the
  cycles of the two ECUs fall, that takes a delay of 30 to 50 ms. After that, late heartbeats arrive at the normal rate. Heartbeats carry no time, so a constant delay goes
  unnoticed.
- An overrun is noticed only if it makes heartbeats too rare. They are sent every second cycle, so the timeout
  is reached from cycles of about 30 ms. In 14 runs each on a virtual machine (Linux, ARM64, GCC release build),
  overruns of 28 and 32 ms always led to a safe state, one of 25 ms in 7 runs and one of 22 ms in 3. With 12 and 18 ms
  the ECU missed every deadline, and the vehicle entered the safe state no more often than without a fault
  (at most once in 14 runs). The ECU
  counts its missed deadlines, which `zerometal inspect` shows, but does not tell the other ECUs.
- A slow ECU is itself slow to notice the loss of a peer, because each of its cycles counts for at most 15 ms
  towards the timeout (see below): four cycles, however long they are.

## Driving

A vehicle with the controller `plant`, such as [configs/emergency-stop.json](../configs/emergency-stop.json), drives.
The plant is the part of the world that the ECUs act on. It simulates a driver, who holds 50 km/h and brakes as hard as
possible after 3 s, and the motion that follows from the forces of brakes and motor. That shows what a fault means for
the vehicle:

| Run with `configs/emergency-stop.json` and   | Distance to stop after the driver braked |
|----------------------------------------------|------------------------------------------|
| no fault                                     | 12.5 m                                   |
| `--fault crash:rear-brakes@3s`               | 23.8 m                                   |
| `--fault crash:front-brakes@3500ms`          | 17.3 m                                   |
| `--fault delay:plant@1s=30ms`                | 12.9 m                                   |
| `--fault mute:rear-brakes@3s`                | 12.5 m                                   |

These are typical of three runs each on one virtual machine. They vary by a metre or so with the moment at which a
fault takes effect, and by more if a pause of the machine leads to the safe state before the driver brakes.
The file has the [check](configuration.md#checks) `stops-within=15m`, so `boot` exits with status 1 if one
of the brakes crashes. It prints the distance when the vehicle stops, `trace` shows the motion, and the [event log](#event-log) has both
moments.

What passes between the ECUs and the plant:

| CAN ID        | Content                                                                 | Kind            |
|---------------|-------------------------------------------------------------------------|-----------------|
| `0x210`       | Brake demand of the driver, 0 to 1000, as the value of sensor 16        | Network message |
| `0x211`       | Motor demand of the driver, the same as the value of sensor 17          | Network message |
| `0x700` + id  | Force that an ECU wants from its actuator, in newtons (32 bits, signed) | Physical signal |
| `0x700`       | Speed in mm/s (16 bits), brake demand (16 bits), distance in mm (32 bits) | Physical signal |

Every number has its highest byte first. Identifiers from `0x700` on stand for the physical world, which a real vehicle
does not send over its network. They share the bus so that a recording or capture has everything, but faults do not
affect them. A muted brake therefore still brakes, although nobody hears from it.

The braking and propulsion ECUs turn the demand into a force. In the safe state, which the safety ECU requests or which
they enter by themselves if the demand is stale for twice the heartbeat timeout, the motor does nothing and the brakes
apply at least half their force. The vehicle then stops even if the driver does nothing. An actuator whose ECU is silent
for 100 ms, such as one that crashed, releases. Without a plant there is no demand, and these ECUs only exchange
heartbeats, as in the built-in vehicle.

The model is one mass of 1500 kg in a straight line on a level road, with air and rolling resistance. Each braking ECU
provides up to 6 kN and the propulsion ECU up to 4.5 kN. Forces build up with a time constant of 50 ms and 100 ms. Tyres
do not slip, both axles are alike, and the other brakes do not make up for a lost one. The values are plausible for a
passenger car but are not taken from one, and the model is not validated. It compares scenarios; it does not predict the
stopping distance of a vehicle.

## Stale values

An ECU that depends on a value from another one, such as the vehicle speed, must notice when it is out of date.
Heartbeats do not show this: an ECU can be alive and still repeat an old measurement. A `SensorValue` therefore
carries a counter that increases with every value sent. The receiver passes it to a `ValueMonitor`, which calls
the value stale once the counter has not changed for a timeout. The receiver decides what to do then.

| Cause                                  | Noticed                                                    |
|----------------------------------------|------------------------------------------------------------|
| The value is no longer sent, or lost   | Yes, after the timeout                                     |
| The sender repeats an old value        | Yes, after the timeout                                     |
| Every value is late by the same time   | Only when the delay begins, and only if the gap it opens reaches the timeout |
| The counter advances but the value is wrong or does not change | No                                 |

Noticing a constant delay would need the time of sending in the message, and so a clock shared by all ECUs.
ZeroMetal's processes have one, but separate ECUs do not without synchronizing their clocks.

The cruise control in [examples/custom-controller](../examples/custom-controller/README.md) uses this. When the
speed is stale it disengages and reports its own safe state, while the rest of the vehicle keeps running: the
safety ECU acts on missing heartbeats, not on the states in them.

## ECU SDK

An ECU is a `Controller` with two callbacks: one per received frame, and one per control cycle that
returns the state to publish. `Ecu` runs one cycle at a time: received frames, control, then the
heartbeat if due. `ecu_main` wraps this in a process with a SocketCAN transport, a periodic loop and
shutdown on `SIGTERM` or `SIGINT`. Tests drive the same controllers with a simulated clock instead.

Cycles start on a fixed grid. After an overrun the next cycle runs at once and any others that were
missed are skipped, not run in a burst. Missed deadlines are counted and printed on exit.

A frame is timestamped when the controller's cycle reads it, not when it arrives.

An ECU that was itself paused must not take its own absence for the silence of its peers. This happens
in practice: virtual machines on a busy host were observed to stop for 170 to 270 ms, longer than the
60 ms heartbeat timeout. Each interval between two cycles therefore counts for at most 15 ms towards
the timeouts of the bundled ECUs, however long it was. The cost is that an ECU lost around a pause can
be noticed up to 60 ms after the pause ends. Repeated pauses delay detection but cannot prevent it,
because every cycle still counts.

An ECU that pauses while its peers keep running is still reported as lost. Pauses that differ between
ECUs also still cause this: a burst of pauses on all CPUs of a virtual machine, each up to 156 ms long, was
observed to end fault-free runs in the safe state. Missed deadlines in
the exit message identify such runs.

## Time and determinism

Controllers obtain time from an injected clock. Live runs use `CLOCK_MONOTONIC` and absolute-deadline
sleeps, which avoids cumulative drift.

Determinism is only available in one configuration: controller logic in a single process, driven by
a simulated clock over the in-memory transport. Multi-process runs on Linux are subject to
scheduler variation, so they are tested with tolerances and measured, not assumed to repeat. [Replay](#replay)
feeds what one ECU received in such a run into the deterministic configuration.

## Safety supervision

The safety ECU is an ordinary ECU whose application is the health monitor and state machine. Its
state machine is a pure function of state, event and time, testable without processes or sockets. It lives in its own library, which depends only on core.
Because it can fail too, the other ECUs monitor its heartbeat and enter their own safe state when it
stops. This models the behaviour for testing; it is not a safety mechanism.

## Memory

Queues and buffers have fixed capacities set at startup. The periodic path should not allocate once
initialized. Nothing enforces this yet.
