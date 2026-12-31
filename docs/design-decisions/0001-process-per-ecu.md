# 0001: One operating system process per ECU

Status: accepted

## Context

Controllers must fail independently, and fault injection must be able to remove one.

## Decision

Each ECU is a separate executable, launched and supervised by the runtime. ECUs communicate only
over the transport.

## Alternatives

Threads in one process are simpler to debug and deterministic scheduling is easier, but one
controller could corrupt another and could not be killed safely. Containers per ECU add a runtime
dependency and startup cost without helping the first milestones.

## Consequences

Process lifecycle handling is required, and multi-process runs are not deterministic (see 0003).
