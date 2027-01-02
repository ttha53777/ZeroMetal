# Testing a CANopen monitor

Does a CANopen node notice that another one is gone? These scenarios test two nodes of
[CANopenLinux](https://github.com/CANopenNode/CANopenLinux), an independent implementation of CANopen, built from unmodified
source. `monitor` is configured to expect a heartbeat of `drive` every 250 ms, and to send an emergency (`0x8130`) if there
is none.

| File                                         | What happens                                    | Expected                           |
|----------------------------------------------|-------------------------------------------------|------------------------------------|
| [silence.json](silence.json)                 | `drive` runs, but nothing it sends arrives      | An emergency within 400 ms         |
| [crash.json](crash.json)                     | `drive` is killed                               | An emergency within 400 ms         |
| [healthy.json](healthy.json)                 | Nothing                                         | No emergency                       |
| [not-configured.json](not-configured.json)   | As in `silence.json`, but `monitor` was not told to expect heartbeats | The check fails |

The last one shows that the others can fail. An emergency is `081#3081`: identifier `0x080` + node, then the error code with
the low byte first.

## Run it

On Ubuntu 24.04, with ZeroMetal built as in its [README](../../README.md#try-it), from this directory:

```bash
git clone --recurse-submodules https://github.com/CANopenNode/CANopenLinux.git
make -C CANopenLinux
for interface in vcan0 vcan1 vcan2; do sudo ../../scripts/setup-vcan.sh $interface; done
zerometal boot silence.json --events silence.jsonl
```

The last lines are about the check. One run printed:

```
zerometal: check frame-within=081#3081@400ms passed: 081#3081111B00000000 appeared 254.468 ms after the first fault
```

`./test.sh "$(command -v zerometal)"` runs all four and compares the results, as the [CI](../../.github/workflows/ci.yml) does with a
fixed version of CANopenLinux.

## Why 400 ms

A heartbeat is sent every 100 ms, so the last one arrives 0 to 100 ms before the fault, and the 250 ms end 150 to 250 ms after
it. This version of CANopenLinux can take another 57 ms to send the emergency; see the
[experiment](../../experiments/canopen/README.md#finding-the-default-build-reports-late). The rest is room for a busy machine.
