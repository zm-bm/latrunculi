# Engine Development

General benchmarking, profiling, and OpenBench automation live outside this
checkout. The built-in `latrunculi bench` command remains available.

## Build and test

For engine changes, the full Release suite and applicable sanitizer test runs
must pass before timing comparisons or merging:

```bash
cmake --preset release-dev
cmake --build --preset release-dev
ctest --preset release-dev
```

Changes to search state, time controls, or thread lifetime need tests with
repeated searches in one engine session. For changes to Python tools or engine
feature export, run the [tool tests](scripts.md#tests).

### Sanitizers

Use `debug-asan-ubsan` for arithmetic, memory, or object lifetime changes and
`debug-tsan` for threading changes. Run both when applicable.

```bash
cmake --preset debug-asan-ubsan
cmake --build --preset debug-asan-ubsan
ctest --preset debug-asan-ubsan
```

Keep leak detection enabled and run LeakSanitizer without a debugger or tracer.

## Tune evaluation

Use completed self-play games with varied openings, and record the starting
engine revision and evaluation. Prepare the games with the starting engine.
Changes to evaluation definitions require fresh preparation:

```bash
./bin/tune prepare --engine release-dev --name pawns-data games.pgn.tar
./bin/tune fit --dataset pawns-data --name pawns-fit
```

Review `cross-validation.json` and `candidate.json` before applying weights:

- Grouped held-out validation must support the proposed weights, with related
  openings kept together. Lower training loss alone is insufficient.
- Investigate large coefficient changes and bound hits; they are review flags,
  not automatic failures.
- Do not change the [preparation](../tools/tuning/dataset.py) or
  [fitting](../tools/tuning/fit.py) policies merely to obtain a passing fit.

Apply the exact supported weights to [parameters.hpp](../src/eval/parameters.hpp),
then rebuild and verify the compiled evaluation:

```bash
cmake --build --preset release-dev
./bin/tune verify pawns-fit --engine release-dev
```

Complete the [engine checks](#build-and-test), then compare runtime and playing
strength. Retain the games, dataset, complete fit, and verification result.
