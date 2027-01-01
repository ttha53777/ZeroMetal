# Proof: faults for software that does not know ZeroMetal

Can ZeroMetal test a program that was not written for it? Here it does so with two nodes of
[CANopenLinux](https://github.com/CANopenNode/CANopenLinux), an independent implementation of CANopen, built from
unmodified source. This is an experiment and not part of the main build.

```
node 1 (monitors node 2) -- zm0-node1 -- gateway, injects faults -- zm0-node2 -- node 2
```

Each node has its own virtual CAN interface. The gateway forwards frames between them, through the same
`FaultyTransport` that ZeroMetal's own ECUs use. Node 2 sends a heartbeat every 100 ms. Node 1 is configured, with
standard CANopen messages, to expect one every 250 ms and sends an emergency (`0x8130`) if there is none.

`proof.py` does not assume when the emergency is due. It works that out from the heartbeats that `candump` saw reach node 1,
and reports missing, late, early and unfounded emergencies, and ones that are not reset when the heartbeats return.

## Results

With CANopenLinux `f1348d4` and CANopenNode `ef9ac3a`, on an ARM64 virtual machine with Ubuntu 24.04:

| Scenario                         | Node 1                                                                      |
|----------------------------------|-----------------------------------------------------------------------------|
| Healthy; frames 100 ms late      | No emergency, correctly                                                     |
| Silence, crash, empty heartbeats | Emergency                                                                   |
| Silence, then recovery           | Emergency, then reset                                                       |
| Frames 200 ms late               | Emergency for the gap at the start, then reset. Data that stays 200 ms old is not noticed |
| 30% of frames lost               | Emergency for each gap longer than 250 ms, and for no other                 |
| Node 2 never started             | No emergency: monitoring starts with the first heartbeat                    |

The last one is how CANopenNode is written, not a fault, but a system that relies on heartbeats alone does not notice a node
that is missing from the start.

### Finding: the default build reports late

An emergency leaves the default build up to about 50 ms after the timeout. `latency.py` measures this without ZeroMetal, 25
timeouts each:

| Build of canopend                    | Median  | Maximum |
|--------------------------------------|---------|---------|
| Default, with `CO_SINGLE_THREAD`     | 30.4 ms | 56.5 ms |
| Multi-threaded                       | 1.7 ms  | 5.5 ms  |

`CO_process()` sends queued emergencies before it checks heartbeats, so a new one waits for the next call. The callback that
would cause that call at once is disabled with `CO_SINGLE_THREAD`. What wakes the loop instead is probably the 50 ms timer of
the status LEDs, judging by the code.

[canopenlinux-emergency.patch](canopenlinux-emergency.patch) enables this one callback in the default build too. Measured side
by side, the median went from 26.3 ms to 1.0 ms and the maximum from 53.3 ms to 4.8 ms. The main loop still wakes 20 times a
second, both idle and with the error active. All scenarios pass with it, in both builds. It is
[proposed to the project](https://github.com/CANopenNode/CANopenLinux/pull/29).

### Failures caused by the machine

Of 200 scenario runs, four failed. Three of them were at the same moment on separate networks, and node 1's own heartbeats
stopped for over 500 ms in each, so the virtual machine had stalled. A separate program later measured a stall of 203 ms. The fourth
reported a crash after 333 ms; its recording was not kept, so that a stall caused it is likely but not shown. Failures now
print the longest gap between node 1's own heartbeats. A CI job would need to treat a run with a stall as inconclusive.

## What this means for ZeroMetal

- Forwarding between interfaces works as a way to inject faults into unmodified programs.
- ZeroMetal exempts identifiers from `0x700` on from faults. CANopen heartbeats are there, so a silenced node still appeared
  alive; the scenario `silence, 0x700 exempt` shows it. `FaultyTransport` now takes the limit as an argument.
- Expectations have to be about any frame, not only about ZeroMetal's own heartbeats and safe-state request.
- Faults have to be able to end. Here the gateway replaces the `FaultyTransport`, which loses delayed frames.
- The gateway looks for frames every 0.2 ms, because `SocketCanTransport` offers no way to wait for one. It also ignores
  extended and remote frames, which other programs may need.

## Run it

On Linux with `vcan` and can-utils, from the repository root:

```bash
git clone --recurse-submodules https://github.com/CANopenNode/CANopenLinux.git ~/CANopenLinux
make -C ~/CANopenLinux
cmake -S experiments/canopen -B ~/canopen-build -G Ninja
cmake --build ~/canopen-build --target canopen-gateway
for job in 0 1 2 3 4; do for node in 1 2; do sudo scripts/setup-vcan.sh zm$job-node$node; done; done
python3 experiments/canopen/proof.py --canopend ~/CANopenLinux/canopend --gateway ~/canopen-build/canopen-gateway
python3 experiments/canopen/latency.py ~/CANopenLinux/canopend zm0-node1
```

The scenarios take about 15 s, five at a time. `--logs <directory>` keeps the recordings. For the multi-threaded build, remove
`-DCO_SINGLE_THREAD` from the `Makefile` of CANopenLinux and link with `-pthread`.
