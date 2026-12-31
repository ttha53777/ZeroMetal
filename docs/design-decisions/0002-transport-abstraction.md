# 0002: Transport interface with in-memory and SocketCAN implementations

Status: accepted

## Context

SocketCAN is realistic but needs Linux kernel support and elevated privileges to create interfaces.
Most logic should be testable without either.

## Decision

Controllers use a narrow frame-oriented interface. The in-memory implementation serves unit tests
and deterministic runs; SocketCAN serves multi-process integration. Fault injection wraps the
interface.

## Consequences

The in-memory transport does not model arbitration, bus load or bus errors, so behaviour that
depends on them is untested by unit tests. `vcan` does not model them faithfully either.
