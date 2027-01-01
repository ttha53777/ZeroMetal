# 0003: Injected clock; determinism only in single-process simulation

Status: accepted

## Context

Scenarios should replay with the same event order. Linux does not schedule processes
deterministically.

## Decision

All time comes from an injected clock. Deterministic execution and replay use one process, a
simulated clock and the in-memory transport; a replay of one ECU takes times and frames from a
capture instead. Live multi-process runs use the monotonic clock and
are measured with tolerances.

## Consequences

Controller logic must be written so it can be stepped by either driver, and must not call the
system clock or sleep directly.
