# Custom controllers

Two ECUs that are not part of ZeroMetal, next to the bundled safety and braking ECUs in
[vehicle.json](vehicle.json):

- [speed_sensor.cpp](speed_sensor.cpp) publishes a simulated vehicle speed.
- [cruise_control.cpp](cruise_control.cpp) uses the speed, and disengages when it is stale.

Each is a complete program. On Linux with a `vcan0` interface, from this directory:

```bash
cmake -S . -B build -G Ninja
cmake --build build
build/zerometal/bin/zerometal boot vehicle.json
```

In another shell, `candump vcan0,201:7FF` shows the speed.

## Things to try

Let the sensor repeat an old speed. The cruise control disengages, and the other ECUs keep running:

```bash
build/zerometal/bin/zerometal boot vehicle.json --duration 5s --fault freeze:speed-sensor@2s
```

Lose the sensor altogether. The safety ECU misses its heartbeats and requests a safe state of every ECU:

```bash
build/zerometal/bin/zerometal boot vehicle.json --duration 5s --fault crash:speed-sensor@2s
```

See [docs/configuration.md](../../docs/configuration.md#custom-programs) for what a custom program must do, and
[docs/architecture.md](../../docs/architecture.md#stale-values) for how stale values are detected.
