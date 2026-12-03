# HalfKP NNUE

Latrunculi uses the frozen Stockfish 12 network with its own scalar and AVX2
inference kernels. NNUE is the sole positional evaluator.

## Network and license

- File: [`nn-82215d0fd0df.nnue`](nn-82215d0fd0df.nnue), the original Stockfish 12 default.
- Architecture: legacy HalfKP, 41,024 inputs, 256 neurons per perspective,
  concatenated into affine layers of 32, 32, and 1 outputs.
- Reference source: Stockfish commit `c306d838697011da0a960758dde3f7ede6849060`.
- Download: https://tests.stockfishchess.org/api/nn/nn-82215d0fd0df.nnue
- SHA256: `82215d0fd0df3cde17fc47ac024c5b5736823ec390200abdd705c44660c69ee4`.
- Size: 21,022,697 bytes.

The [Stockfish network repository](https://github.com/official-stockfish/networks)
distributes the weights under CC0; its legal text is retained in [LICENSE](LICENSE).
The independent reference scores were obtained from the pinned GPLv3 Stockfish source.

## Integration

The network is version-controlled and embedded in each executable through
[incbin](../third_party/incbin/README.md). Replacing it requires rebuilding;
there is no runtime network selection.

The [loader](../src/eval/network.cpp) validates the format and arithmetic bounds
once at startup, then shares immutable weights across workers. The recorded and
reported hash identifies the expected network; the loader does not compute a
checksum of the embedded bytes.

`__AVX2__` selects AVX2 inference at compile time; otherwise inference is scalar.
There is no runtime CPU fallback. The `eval` console command reports the network, backend,
raw score, and adapted static score.

## Arithmetic and state contract

Raw inference must match Stockfish's `Eval::NNUE::compute_eval()` for the pinned
network. HalfKP excludes kings as piece features, indexes other pieces relative
to each king, and rotates squares by `^63` for Black. Transformer activations are
clipped to `[0,127]`; hidden affine outputs shift right by six bits and clip to
the same range. The final numerator is divided by 16, truncating toward zero.

The [score adapter](../src/eval/evaluation.cpp) computes
`score = clamp(trunc(raw * 5 / 4) + tempo_bonus, -30000, 30000)`, retaining
Stockfish 12's internal scale. The side-to-move tempo bonus defaults to 28 and is
exposed as `TempoBonus` in tuning builds. UCI reporting converts ordinary
scores to centipawns with `trunc(score * 100 / 208)`; mate scores remain distances.
Search uses internal scores, independently of its material exchange prices.
Latrunculi handles rules and draws separately and does not apply Stockfish's
rule-50 damping.

Each board-history entry owns both perspectives' accumulators. Board movement
describes the changed non-king pieces; NNUE derives child sums from the parent
and feature deltas in one pass, refreshing the affected perspective when a king
moves. Unmake restores the parent snapshot. Null moves copy both accumulators
and change the inference ordering.

## Regression tests

NNUE checks run in the ordinary [unit-test suite](../README.md#development),
without Python, Stockfish, or an external corpus.
[Reference fixtures](../tests/eval/nnue_reference.test.cpp) retain 49 histories
and independent raw scores selected after an exact 10,033-case comparison with
Stockfish. Their selection rule and checksums are recorded beside the fixtures.

Tests check incremental state against scalar refresh through moves and unmakes,
frozen scores, FEN reconstruction, copying, and state restoration. AVX2 builds
also compare scalar and AVX2 intermediate results. Separate tests cover feature
indices, score adaptation, clipping, network decoding, and worker independence.

These checks establish agreement on the exercised cases, not playing strength.
Changing the network or format requires new independently established expected
scores; generating them from Latrunculi would defeat the reference check.
