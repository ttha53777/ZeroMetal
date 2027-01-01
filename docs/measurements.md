# Measurements

These numbers describe one virtual machine on one day. They are not a guarantee, and they say nothing
about ECUs on real hardware. Measure your own system before relying on any of them.

## Running

On Linux with a `vcan` interface that carries no other traffic:

```bash
cmake --preset release && cmake --build --preset release
./build/Linux/release/bin/zerometal-measure vcan0 2>ecus.log
```

With two more such interfaces, it also measures the delay of the gateways:

```bash
./build/Linux/release/bin/zerometal-measure vcan0 vcan1 vcan2 2>ecus.log
```

This takes about 75 seconds. The output of the ECUs goes to `ecus.log`. `--quick` takes about a second and
only checks that the program works; the test suite uses it and does not judge the values.

## What is measured

All times come from the monotonic clock of one host. Percentiles use the nearest-rank method.

- **Message latency:** from just before a frame is sent to just after another socket receives it. 10,000
  frames, 1 ms apart, on an otherwise silent bus. The receiver polls without sleeping, so this is the cost
  of the transport alone. An ECU reads its frames once per 10 ms cycle, which adds up to 10 ms.
- **Through two gateways:** the same, but sent on the interface of one ECU and received on that of another, each with a
  [gateway](configuration.md#programs-that-do-not-know-zerometal) to the bus. No faults are injected.
- **Scheduling jitter:** how late a 10 ms periodic loop wakes up. 2,000 cycles of the loop used by
  `ecu_main`, without any work in it, in a process next to a running vehicle. A long delay counts as one
  late cycle, not as one for every cycle it covers.
- **Fault detection latency:** from just before `SIGKILL` is sent to the braking ECU until the safe-state
  request is received. 200 trials, each with a new vehicle and the fault at a random point of the heartbeat
  period. The observer polls every 100 µs or so, which is included. With 200 samples, p99 rests on the
  three slowest trials.

## Results

2026-12-31. Lima 2.3.2 virtual machine (Apple Virtualization framework, 4 CPUs, 3 GiB) on an Apple M1 with
macOS 26.5. Ubuntu 24.04, Linux 6.8.0-155-generic aarch64, GCC 13.3.0, Release build. No message was lost
and no vehicle entered the safe state before its fault in any run.

Three consecutive runs. No build was running, but the host was not idle: its load average was between 2
and 9 on 8 CPUs.

| Measurement (ms)        | Run |    p50 |    p99 |     max | samples |
|-------------------------|-----|--------|--------|---------|---------|
| Message latency         | 1   |  0.004 |  0.022 |   0.906 |   10000 |
|                         | 2   |  0.004 |  0.021 |   0.945 |   10000 |
|                         | 3   |  0.004 |  0.016 |   0.310 |   10000 |
| Scheduling jitter       | 1   |  0.512 |  2.380 |  10.904 |    2000 |
|                         | 2   |  1.213 |  2.435 |  12.087 |    2000 |
|                         | 3   |  0.979 |  3.193 |  19.460 |    2000 |
| Fault detection latency | 1   | 61.775 | 80.001 | 128.427 |     200 |
|                         | 2   | 61.646 | 79.616 |  80.776 |     200 |
|                         | 3   | 62.009 | 78.221 |  80.986 |     200 |

One run while the host also built the project in a container:

| Measurement (ms)        |    p50 |    p99 |     max | samples |
|-------------------------|--------|--------|---------|---------|
| Message latency         |  0.014 |  0.769 |  25.737 |   10000 |
| Scheduling jitter       |  1.558 |  2.685 |   8.531 |    2000 |
| Fault detection latency | 62.479 | 78.989 |  79.761 |     200 |

Version 0.1.0 on 2027-01-01, once, in a newly created virtual machine with the same configuration. No message was lost
and no vehicle entered the safe state before its fault:

| Measurement (ms)        |    p50 |    p99 |     max | samples |
|-------------------------|--------|--------|---------|---------|
| Message latency         |  0.004 |  0.038 |   3.696 |   10000 |
| Scheduling jitter       |  1.557 |  4.947 |   8.451 |    2000 |
| Fault detection latency | 61.735 | 78.936 |  81.236 |     200 |

The gateways on 2027-01-01, before a release, with Linux 6.8.0-163-generic and otherwise the same configuration. Three
consecutive runs; the load average of the host was between 2 and 4. No message was lost and no vehicle entered the safe
state before its fault:

| Measurement (ms)        | Run |    p50 |    p99 |     max | samples |
|-------------------------|-----|--------|--------|---------|---------|
| Message latency         | 1   |  0.004 |  0.022 |   0.961 |   10000 |
|                         | 2   |  0.004 |  0.012 |   0.095 |   10000 |
|                         | 3   |  0.004 |  0.013 |   6.266 |   10000 |
| Through two gateways    | 1   |  0.045 |  0.121 |   2.235 |   10000 |
|                         | 2   |  0.045 |  0.230 |   6.766 |   10000 |
|                         | 3   |  0.045 |  0.230 |  17.832 |   10000 |
| Scheduling jitter       | 1   |  1.107 |  2.474 |  11.137 |    2000 |
|                         | 2   |  0.743 |  2.591 |  22.489 |    2000 |
|                         | 3   |  0.722 |  2.480 |   9.686 |    2000 |
| Fault detection latency | 1   | 61.844 | 80.367 | 105.918 |     200 |
|                         | 2   | 61.030 | 77.999 |  78.203 |     200 |
|                         | 3   | 61.213 | 78.982 |  79.197 |     200 |

## Reading the results

Two gateways add about 0.04 ms to a typical frame, less than the 0.1 ms or more that a frame occupies a real bus at
1 Mbit/s. The gateways have to be woken up, so like any process they can be late: by 18 ms in the worst of 30,000 frames.

Fault detection is dominated by the configured timing, not by the transport. The fault happens 0 to 20 ms
after the last heartbeat, the safety ECU reads that heartbeat in a cycle up to 10 ms after it was sent, and
it notices the 60 ms timeout in the first or second cycle that reaches it. That predicts 40 to 80 ms, which
matches p50 and p99. A timeout of 60 ms therefore means detection within about 80 ms, plus any pause.

The 128 ms maximum is outside that range. The cause was not recorded; pauses of this virtual machine of a
similar length have been observed (see [architecture](architecture.md)).

Jitter is mostly well below the 10 ms control period, but its maximum exceeds it in every run without a
build. General-purpose Linux in a virtual machine gives no upper bound.

Not measured: gateways under load or with faults, the mute fault, other ECUs, x86-64, a physical Linux machine and a real-time kernel.
