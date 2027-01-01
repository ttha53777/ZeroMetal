# 0005: JSON vehicle files, read with nlohmann/json

Status: accepted. Replaces the part of [0004](0004-build-and-dependencies.md) that rules out runtime
dependencies.

## Context

The ECUs of a vehicle were compiled in. Describing them in a file needs a parser. The candidates were JSON
and YAML.

## Decision

- Files are standard JSON, read with nlohmann/json, fetched at a pinned release verified by SHA-256.
- Only the command line uses the library. ECU programs receive their part of the configuration as
  command-line arguments, so custom controllers need neither the file format nor the library.
- Unknown and repeated keys are errors. nlohmann/json keeps the last of two repeated keys, so the parser
  checks for them.

## Consequences

- Files cannot contain comments. YAML would allow them, but its implicit typing allows more mistakes, and its
  parsers are larger dependencies.
- The library is header-only and lengthens the compilation of one source file. It is under the MIT license,
  whose notice must accompany binaries that are distributed.
- The configuration of a running ECU is visible in the process list.
