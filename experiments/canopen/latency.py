#!/usr/bin/env python3
"""Measures how late canopend reports a lost heartbeat. Does not use ZeroMetal: this script plays node 2."""
import random
import socket
import statistics
import struct
import subprocess
import sys
import tempfile
import time

FRAME = struct.Struct("=IB3x8s")
TIMEOUT_MS = 250
REPETITIONS = 25


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: latency.py <canopend> <interface>")
    canopend, interface = sys.argv[1:]
    random.seed(1)
    late = []
    with tempfile.TemporaryDirectory() as storage, socket.socket(
            socket.PF_CAN, socket.SOCK_RAW, socket.CAN_RAW) as can:
        can.bind((interface,))
        can.settimeout(1)

        def receive(identifier, start):
            while True:
                received, _, data = FRAME.unpack(can.recv(FRAME.size))
                if received == identifier and data.startswith(start):
                    return

        node = subprocess.Popen([canopend, interface, "-i", "1", "-s", f"{storage}/"],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            time.sleep(0.5)
            # Object 0x1016, entry 1: expect a heartbeat of node 2.
            can.send(FRAME.pack(0x601, 8, struct.pack("<BHBI", 0x23, 0x1016, 1, 2 << 16 | TIMEOUT_MS)))
            receive(0x581, b"\x60")
            for _ in range(REPETITIONS):
                for _ in range(3):
                    can.send(FRAME.pack(0x702, 1, b"\x7f"))
                    last = time.monotonic()
                    time.sleep(0.1)
                receive(0x081, b"\x30\x81")
                late.append((time.monotonic() - last) * 1000 - TIMEOUT_MS)
                time.sleep(random.uniform(0.05, 0.2))
        finally:
            node.terminate()
            node.wait()
    print(f"{len(late)} timeouts, reported late by: min {min(late):.1f} ms, "
          f"median {statistics.median(late):.1f} ms, max {max(late):.1f} ms")


if __name__ == "__main__":
    main()
