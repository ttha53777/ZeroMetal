# Development

## Environments

| Environment                  | Build and unit tests | Sanitizers        | SocketCAN |
|------------------------------|----------------------|-------------------|-----------|
| Ubuntu 24.04 (native or VM)  | Yes                  | ASan, UBSan, TSan | Yes, with `linux-modules-extra` |
| Docker Desktop on macOS      | Yes                  | ASan, UBSan, TSan | No        |
| macOS with Apple Clang       | Portable code        | See below         | No        |

The toolchain is GCC 13, Clang 18, CMake 3.28 and Ninja, installed by `scripts/install-deps.sh`.
The project itself requires CMake 3.25 or newer. The container and VM use the host's architecture,
ARM64 on Apple Silicon. CI covers both ARM64 and x86-64.

## Presets

| Preset       | Purpose                                  |
|--------------|------------------------------------------|
| `debug`      | Default development build                |
| `release`    | Optimized build                          |
| `asan-ubsan` | AddressSanitizer and UBSan               |
| `tsan`       | ThreadSanitizer                          |
| `tidy`       | Build with clang-tidy (no test step)     |

`cmake --workflow --preset <name>` configures, builds and tests. Build trees are in
`build/<system>/<preset>`. Presets treat warnings as errors. To select a compiler, set `CXX` for a
new build tree.

## Docker

`scripts/dev.sh` builds the image if needed and runs a command in it; with no arguments it opens a
shell. Build trees live in a named volume, so they are not visible on the host. Remove them with
`docker compose -f docker/compose.yaml down --volumes`.

## Virtual CAN on macOS

Docker containers share the kernel of Docker Desktop's VM. On Docker Desktop with kernel
`6.10.14-linuxkit`, `/proc/config.gz` shows `# CONFIG_CAN is not set`, and creating a `vcan` or
`vxcan` link fails with `Unknown device type`. CAN is neither built in nor available as a module, so
`--privileged` or `NET_ADMIN` does not help. Other Docker Desktop versions may differ; check with:

```bash
docker run --rm alpine sh -c 'uname -r; zcat /proc/config.gz | grep CONFIG_CAN'
```

Use a Linux VM instead. With [Lima](https://lima-vm.io) 2.0 or newer (`brew install lima`), from the
repository root:

```bash
limactl start --name=zerometal --mount-only "$PWD" scripts/lima/zerometal-dev.yaml
limactl shell zerometal
```

Inside the VM the shell starts in the repository, mounted read-only. Install the toolchain, create
the interface and build into the VM's own disk:

```bash
sudo scripts/install-deps.sh
sudo scripts/setup-vcan.sh
cmake --preset debug -B ~/build/debug
cmake --build ~/build/debug
ctest --test-dir ~/build/debug --output-on-failure
```

The SocketCAN tests run only when `ZEROMETAL_TEST_CAN_INTERFACE` names an interface that is up;
otherwise CTest reports them as skipped:

```bash
ZEROMETAL_TEST_CAN_INTERFACE=vcan0 ctest --test-dir ~/build/debug --output-on-failure
```

The tests of the gateway also need two interfaces for ECUs, such as
`ZEROMETAL_TEST_ECU_INTERFACES=vcan1,vcan2`.

Use an interface that carries no other traffic, and a different one for each test run in progress.
The whole suite takes about 40 seconds, 30 of them in the fault-free run of the milestone test. To leave
that one out, add `-E ThirtySeconds`.

The tests that run ECU processes depend on timing and can fail if the machine pauses for long enough,
which a virtual machine on a busy host does. Look for a large number of missed deadlines in the output, and
repeat the test on an idle machine before suspecting the code.

Check the bus with `candump vcan0` in one shell and `cansend vcan0 123#DEADBEEF` in another. The
interface does not survive a reboot. `limactl delete -f zerometal` removes the VM.

`scripts/check.sh` writes into `build/`, so run it from a writable copy of the repository.

## Running the vehicle

On a system with a `vcan0` interface:

```bash
cd ~/build/debug/bin
./zerometal boot                    # until Ctrl-C; or: boot --duration 30s --events run.jsonl
./zerometal status                  # in another shell, like the following
./zerometal trace                   # every frame, until Ctrl-C
./zerometal inspect braking         # process, cycle times and faults
./zerometal fault braking drop=30%  # lose some of its frames
./zerometal shutdown
```

To repeat what one ECU did in a run, see [replay](architecture.md#replay). It needs no CAN interface, so a capture
made elsewhere can also be replayed in Docker if the program is at the same path, or with `--program`.

Each ECU can also be run on its own, for example `./zerometal-safety vcan0`. It then takes its place in the
built-in vehicle; run it without arguments to see the options that change this.

To run another vehicle, pass a [configuration file](configuration.md):
`./zerometal boot <repository>/configs/split-brakes.json`.

`candump vcan0` shows the heartbeats (`101` to `103`) and, after the fault, the safe-state request
(`010`).

## Native macOS

Install CMake and Ninja, then use `debug` or `release`. With Apple Clang 15 on macOS 26, programs
built with AddressSanitizer or ThreadSanitizer crash at startup, including an empty one, so use the
container for the sanitizer presets. A newer Apple toolchain may behave differently.

## ThreadSanitizer on Linux

If a ThreadSanitizer binary aborts with `unexpected memory mapping`, the kernel's address
randomization entropy is too high for the runtime. `sudo sysctl vm.mmap_rnd_bits=28` resolves it.
CI does this.

## Releasing

1. Set the version in `CMakeLists.txt`, and add a section with the date to `CHANGELOG.md`.
2. Follow the steps in the README on a newly created Ubuntu 24.04 machine, to find what it does not mention.
3. Push to `main` and wait until CI has passed for that commit.
4. Tag it and push the tag: `git tag -a v<version> -m "ZeroMetal <version>"`, `git push origin v<version>`.
5. Create a GitHub release from the tag, with the section of the changelog as its text.
