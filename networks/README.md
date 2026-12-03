# HalfKP NNUE

Latrunculi embeds the frozen Stockfish 12 network as its positional evaluator.

## Network and license

- File: [`nn-82215d0fd0df.nnue`](nn-82215d0fd0df.nnue), the original Stockfish 12 default.
- Architecture: legacy HalfKP, 41,024 inputs, 256 neurons per perspective,
  concatenated and passed through dense layers with 32, 32, and 1 outputs.
- Reference source: Stockfish commit `c306d838697011da0a960758dde3f7ede6849060`.
- Download: https://tests.stockfishchess.org/api/nn/nn-82215d0fd0df.nnue
- SHA256: `82215d0fd0df3cde17fc47ac024c5b5736823ec390200abdd705c44660c69ee4`.

The [Stockfish network repository](https://github.com/official-stockfish/networks)
distributes the weights under CC0; [LICENSE](LICENSE) retains the legal text.
Independent reference scores come from the pinned GPLv3 Stockfish source.

## Integration

The weights are embedded in the executable; replacing them requires a rebuild.
The `eval` console command reports the network, backend, raw score, and adapted
static score.

## Score conversions

Raw inference divides the final network numerator by 16, truncating toward zero.

Search uses `clamp(trunc(raw * 5 / 4) + tempo_bonus, -30000, 30000)`.
`TempoBonus` defaults to 28 internal units and is tunable in tuning builds.
UCI converts ordinary scores with `trunc(score * 100 / 208)`; mate scores remain
distances. Search's material exchange prices use a separate scale.

## Verification

Tests check independent
[Stockfish raw-score fixtures](../tests/eval/nnue_reference.test.cpp) and
incremental accumulators against full refresh. AVX2 builds also check agreement
with scalar inference.
