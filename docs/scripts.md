# Evaluation tuning

Use `./bin/tune` to fit the handcrafted evaluation from games and verify the
compiled weights. Run these examples from the repository root.

## Setup

The Python tools require Python 3.12+.

```bash
python3 -m venv tools/.venv
tools/.venv/bin/python -m pip install -r tools/requirements.txt
```

## `tune`

`./bin/tune` fits linear evaluation weights from PGNs and checks them against a
compiled engine. See [tuning guidelines](engine-development.md#tune-evaluation).

### Usage

Prepare games with `release-dev`, then fit weights:

```bash
./bin/tune prepare --engine release-dev --name pawns-data games.pgn.tar
./bin/tune fit --dataset pawns-data --name pawns-fit
```

After reviewing a supported fit, copy its exact weights into
[`src/eval/parameters.hpp`](../src/eval/parameters.hpp), then rebuild and verify:

```bash
cmake --build --preset release-dev
./bin/tune verify pawns-fit --engine release-dev
```

### Commands

- `prepare`: create a dataset from an engine built with the starting weights and
  one or more `.pgn`, `.pgn.bz2`, or `.pgn.tar` files.
  Requires at least 40,000 valid games and 20,000 retained opening groups.
  The engine and PGNs must remain unchanged during preparation.
- `fit`: fit weights from a prepared dataset; the original engine and PGNs are
  no longer needed.
- `verify FIT`: check that the compiled weights and evaluation invariants match
  a supported fit. Requires only the fit directory and engine binary.

### Options

`prepare` and `fit` require exactly one of `--name` or `--output`.

| Option | Command | Meaning |
| --- | --- | --- |
| `--engine BUILD` | `prepare`, `verify` | Engine: `build/BUILD/latrunculi`. |
| `--dataset DATA` | `fit` | Prepared dataset: `tools/tuning/output/DATA/`. |
| `--name NAME` | `prepare`, `fit` | Save under `tools/tuning/output/NAME/`. |
| `--output PATH` | `prepare`, `fit` | Explicit output directory instead of `--name`. |

`FIT` names also select `tools/tuning/output/FIT/`. Names resolve within this
checkout. Engine, dataset, and fit arguments containing `/` are explicit paths
(for example `./prepared`).

### Results

- Prepared data: `development.jsonl`, with input and filtering records in `manifest.json`.
- Fit results: `cross-validation.json` for validation and `candidate.json` for
  integer weights and review flags.

If `cross_validation_supported` is false in `candidate.json`, the fit retains
the baseline weights.

Rerun the same command to reuse matching outputs: `prepare` validates the existing
dataset, while `fit` reuses completed checkpoints and reruns interrupted work.

Changed data, policy, tools, or dependencies require a fresh fit directory.
Tool changes affecting only fitting or the CLI leave matching prepared datasets
reusable and completed fits verifiable.
Unsupported output formats require fresh preparation or fitting as applicable.

## Tests

Run the [tool tests](../tools/tests/) after changing the tools or their feature-export interface:

```bash
tools/.venv/bin/python -m unittest discover -s tools/tests -t . -p 'test_*.py'
```

Tests use temporary fixtures without running engine games.
