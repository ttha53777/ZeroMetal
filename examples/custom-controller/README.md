# Custom controller

An ECU that is not part of ZeroMetal: a speed sensor that runs next to the bundled safety and braking ECUs.
[speed_sensor.cpp](speed_sensor.cpp) is the whole program, and [vehicle.json](vehicle.json) adds it to a
vehicle.

On Linux with a `vcan0` interface, from this directory:

```bash
cmake -S . -B build -G Ninja
cmake --build build
build/zerometal/bin/zerometal boot vehicle.json
```

In another shell, `candump vcan0,200:7FF` shows the speed. Stop the program to see the vehicle react:

```bash
pkill -KILL speed-sensor
```

The safety ECU misses its heartbeats and requests a safe state. See
[docs/configuration.md](../../docs/configuration.md#custom-programs) for what a custom program must do.
