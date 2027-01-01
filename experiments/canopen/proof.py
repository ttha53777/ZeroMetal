#!/usr/bin/env python3
"""Runs two unmodified CANopenLinux nodes with a faulty network between them. See README.md.

Node 1 monitors the heartbeat of node 2. The expected emergencies are worked out from the heartbeats that
really reached node 1, as recorded by candump, and compared with those it sent.
"""
import argparse
import concurrent.futures
import pathlib
import queue
import re
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time

PERIOD_MS = 100
TIMEOUT_MS = 250
# The default build of canopend sends an emergency up to 50 ms after it noticed the cause, see README.md. The
# rest is for scheduling.
REPORT_DELAY = 0.075
# A silence this close to the timeout may or may not be detected.
MARGIN = 0.020
TIMEOUT = TIMEOUT_MS / 1000
FRAME = struct.Struct("=IB3x8s")

# name, gateway arguments, what happens to the process of node 2, whether an emergency is expected
SCENARIOS = [
    ("healthy", [], None, False),
    ("silence", ["--fault-from-2", "mute@2s"], None, True),
    ("silence, 0x700 exempt", ["--fault-from-2", "mute@2s", "--exempt-physical-signals"], None, False),
    ("silence, then recovery", ["--fault-from-2", "mute@2s", "--clear-at", "3s"], None, True),
    ("crash", [], "crash", True),
    ("never started", [], "absent", False),
    ("empty heartbeats", ["--fault-from-2", "malform@2s=100%"], None, True),
    ("delay 100 ms", ["--fault-from-2", "delay@2s=100ms"], None, False),
    ("delay 200 ms", ["--fault-from-2", "delay@2s=200ms"], None, True),
    ("loss 30%", ["--fault-from-2", "drop@2s=30%"], None, True),
]


def write_object(interface, node, index, subindex, value, size):
    """Writes an entry of the object dictionary with an expedited SDO download, and waits for the answer."""
    with socket.socket(socket.PF_CAN, socket.SOCK_RAW, socket.CAN_RAW) as can:
        can.bind((interface,))
        can.settimeout(1)
        command = 0x23 | ((4 - size) << 2)
        data = struct.pack("<BHBI", command, index, subindex, value)
        can.send(FRAME.pack(0x600 + node, 8, data))
        while True:
            identifier, _, answer = FRAME.unpack(can.recv(FRAME.size))
            if identifier == 0x580 + node:
                if answer[0] != 0x60:
                    raise RuntimeError(f"node {node} refused to write {index:#x}: {answer.hex()}")
                return


def read_log(path):
    frames = []
    for line in path.read_text().splitlines():
        match = re.fullmatch(r"\((\d+\.\d+)\) \S+ ([0-9A-F]+)#([0-9A-F]*)(?: [RT])?", line)
        if match:
            frames.append((float(match[1]), int(match[2], 16), bytes.fromhex(match[3])))
    return frames


def evaluate(frames, end):
    """Returns the detections as (gap start, delay), the recoveries, and what is wrong with them."""
    # State 0 is the boot-up message, which does not start the monitoring.
    beats = [t for t, i, data in frames if i == 0x702 and len(data) == 1 and data[0] != 0]
    alarms = [t for t, i, data in frames if i == 0x081 and data[:2] == b"\x30\x81" and data[3] == 0x1B]
    resets = [t for t, i, data in frames if i == 0x081 and data[:2] == b"\x00\x00" and data[3] == 0x1B]
    problems, detections, recoveries = [], [], []
    unexplained = list(alarms)
    for beat, following in zip(beats, beats[1:] + [None]):
        silence_end = following or end
        silence = silence_end - beat
        found = [t for t in unexplained if beat < t <= silence_end + REPORT_DELAY]
        needed = MARGIN if following else REPORT_DELAY  # Near the end, the report can still be on its way.
        if silence > TIMEOUT + needed and not found:
            problems.append(f"silence of {silence * 1000:.0f} ms not reported")
        if silence < TIMEOUT - MARGIN:
            continue
        for alarm in found:
            unexplained.remove(alarm)
            detections.append(alarm - beat)
            if not TIMEOUT - 0.005 <= alarm - beat <= TIMEOUT + REPORT_DELAY:
                problems.append(f"reported {(alarm - beat) * 1000:.0f} ms after the last heartbeat")
        if found and following:
            reset = next((t for t in resets if t >= following - 0.001), None)
            if reset is None or reset - following > REPORT_DELAY:
                problems.append("heartbeats came back, but the emergency was not reset in time")
            else:
                recoveries.append(reset - following)
    problems += ["reported a silence that did not happen"] * len(unexplained)
    return detections, recoveries, problems


def run(scenario, options, root, free_interfaces):
    """Runs one scenario on a pair of interfaces of its own. Returns whether it passed, and a description."""
    name, gateway_arguments, process_fault, alarm_expected = scenario
    directory = root / re.sub(r"\W+", "-", name)
    directory.mkdir()
    interfaces = free_interfaces.get()
    processes = []

    def start(*command, **keywords):
        processes.append(subprocess.Popen(command, **keywords))
        return processes[-1]

    log = directory / "node1.log"
    gateway_log = directory / "gateway.log"
    try:
        with log.open("w") as output:
            start("stdbuf", "-oL", "candump", "-L", interfaces[0], stdout=output)
        with gateway_log.open("w") as output:
            gateway = start(options.gateway, *interfaces, *gateway_arguments, stdout=output)
        time.sleep(0.2)
        nodes = {}
        for node, interface in enumerate(interfaces, 1):
            if node == 2 and process_fault == "absent":
                continue
            storage = directory / f"storage{node}"
            storage.mkdir()
            with (directory / f"canopend{node}.log").open("w") as output:
                nodes[node] = start(options.canopend, interface, "-i", str(node), "-s", f"{storage}/",
                                    stdout=output, stderr=output)
        time.sleep(0.5)
        write_object(interfaces[0], 1, 0x1017, 0, PERIOD_MS, 2)
        write_object(interfaces[0], 1, 0x1016, 1, 2 << 16 | TIMEOUT_MS, 4)
        if 2 in nodes:
            write_object(interfaces[1], 2, 0x1017, 0, PERIOD_MS, 2)
        time.sleep(1.5)
        if process_fault == "crash":
            nodes[2].kill()
            nodes[2].wait()
        time.sleep(options.seconds)
        end = time.time()
        for node, process in nodes.items():
            if process.poll() is not None and not (node == 2 and process_fault == "crash"):
                raise RuntimeError(f"node {node} ended unexpectedly")
        if gateway.poll() is not None:
            raise RuntimeError("the gateway ended unexpectedly")
        gateway.send_signal(signal.SIGTERM)
        gateway.wait(5)
    finally:
        for process in processes:
            if process.poll() is None:
                process.terminate()
        for process in processes:
            try:
                process.wait(5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        free_interfaces.put(interfaces)

    frames = [frame for frame in read_log(log) if frame[0] <= end]
    detections, recoveries, problems = evaluate(frames, end)
    if process_fault != "absent" and not any(i == 0x702 for _, i, _ in frames):
        problems.append("no heartbeat of node 2 reached node 1, so nothing was tested")
    if "lost=0" not in gateway_log.read_text():
        problems.append("the gateway lost frames")
    if bool(detections) != alarm_expected:
        problems.append("an emergency was " + ("expected" if alarm_expected else "not expected"))
    if problems:
        own = [t for t, i, data in frames if i == 0x701 and data != b"\x00"][2:]
        longest = max((b - a for a, b in zip(own, own[1:])), default=0)
        problems.append(f"longest gap between node 1's own heartbeats: {longest * 1000:.0f} ms, should be {PERIOD_MS}; "
                        "if much longer, the machine stalled")
    times = ", ".join(f"{d * 1000:.1f}" for d in detections) or "-"
    resets = ", ".join(f"{d * 1000:.1f}" for d in recoveries) or "-"
    lines = [f"{'FAIL' if problems else 'ok':<5}{name:<24}detected after ms: {times:<32} reset after ms: {resets}"]
    lines += [f"       {problem}" for problem in problems]
    return not problems, "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--canopend", required=True)
    parser.add_argument("--gateway", required=True)
    parser.add_argument("--seconds", type=float, default=4, help="duration of a scenario after its preparation")
    parser.add_argument("--only", help="run the scenarios with this text in their name")
    parser.add_argument("--jobs", type=int, default=5, help="scenarios at a time, each on its own interfaces")
    parser.add_argument("--logs", type=pathlib.Path, help="new directory to keep the recordings in")
    options = parser.parse_args()
    with tempfile.TemporaryDirectory() as temporary:
        root = options.logs or pathlib.Path(temporary)
        if options.logs:
            root.mkdir(parents=True)
        scenarios = [scenario for scenario in SCENARIOS if not options.only or options.only in scenario[0]]
        free_interfaces = queue.Queue()
        for job in range(options.jobs):
            free_interfaces.put((f"zm{job}-node1", f"zm{job}-node2"))
        passed = []
        with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
            for success, text in pool.map(lambda s: run(s, options, root, free_interfaces), scenarios):
                print(text, flush=True)
                passed.append(success)
    return 0 if passed and all(passed) else 1


if __name__ == "__main__":
    sys.exit(main())
