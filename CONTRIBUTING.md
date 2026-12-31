# Contributing

## Before opening a pull request

Run `scripts/dev.sh scripts/check.sh` (or `scripts/check.sh` on Ubuntu 24.04). It checks formatting,
builds with GCC and Clang, runs the tests under the sanitizers and runs clang-tidy.
`scripts/format.sh` applies formatting.

## Code

- C++20 without compiler extensions.
- Own resources with RAII types. No owning raw pointers, and no file descriptor or process without
  an owner that closes or reaps it.
- Bound every queue and buffer, and define what happens when it is full.
- Keep Linux-specific code behind the transport and runtime boundaries.
- Fix warnings and analysis findings. If a suppression is unavoidable, limit it to one line and
  explain why.
- A new runtime dependency needs a design decision record in `docs/design-decisions/`.

## Tests

- Add unit tests for new behaviour. Prefer the in-memory transport and a simulated clock over
  sleeping.
- Integration tests cover real processes and sockets, with explicit timeouts.
- A bug fix comes with a regression test that fails without it.
- State measured results with the machine, kernel, build type and sample count.

## Commits

Use [Conventional Commits](https://www.conventionalcommits.org/) (`feat:`, `fix:`, `docs:`,
`build:`, `ci:`, `test:`, `refactor:`). Never commit secrets or build output.
