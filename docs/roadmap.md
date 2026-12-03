# Engine roadmap

Current priorities:

1. Adjust quiet-move reductions using history.
2. Learn static-evaluation corrections.
3. Refine LMR verification policy.

## Search

### Adjust quiet-move reductions using history

Use quiet history to reduce promising late moves less and poor moves more,
following Weiss and Ethereal. Adapt the adjustment to Latrunculi's history scale.

### Learn static-evaluation corrections

Use correction history to learn recurring static-evaluation errors and adjust
pruning, using Weiss as a reference. Account for search bounds and keep
corrections separate from cached raw evaluations.

### Refine LMR verification policy

Try full-depth, null-window verification before a full-window re-search when a
reduced PV search beats alpha, as in Ethereal. The extra search may save
full-window work.

Separately, explore adapting verification depth to the reduced search result.

### Refine deferred-capture placement

Explore whether deferred captures should precede quiet moves with poor history.
A zero-score split increased cold search cost without a clear warm-search
benefit and was not strength-tested. Another attempt needs a better boundary.

### Simplify final-result and progress reporting

Consider returning the selected `RootLine` from `Worker::search()` so result
selection has no reporting side effects. Publish final search information,
best move, and diagnostics together under the state lock before idle becomes
visible.

Independently, consider reporting only completed iterations and an unconditional
final summary. This would remove root-improvement reporting and duplicate
suppression, but delay feedback during long iterations and potentially omit
provisional improvements from interrupted iterations. Throttled updates remain
an alternative. Whether incomplete iterations can supply the final move is a
separate decision.

### Separate the TT interface from its storage

Hide `TTEntry`, `TTCluster`, and generation encoding behind the probe/store
interface.

## Evaluation and endgames

- Add optional Syzygy WDL/DTZ probing with user-supplied files.
- Compare engine choices with external tablebase results to diagnose recurring
  endgame errors, accounting for the fifty-move rule.
- Add a built-in KPK bitbase for king-and-pawn versus king endings, including
  promotion and fifty-move handling.
- Recognize wrong-bishop rook-pawn draws, accounting for king placement, side
  to move, and promotion threats.

## Performance and parallelism

### Optimize NNUE inference for ARM64

Investigate NEON kernels to speed up ARM64 inference, with exact scalar agreement.

### Reduce SEE cost and unnecessary calls

Reduce the exchange-loop cost and avoid evaluating an already-searched TT move
again. Preserve the existing treatment of non-king pins.

### Reduce move-picker scanning

Explore sorting or cached selection to reduce scans for quiet moves and deferred
captures. Preserve history snapshots and tie order.

### Store evaluation-only TT entries

Explore storing static evaluations without searched bounds. Weigh saved
evaluation work against extra table traffic and displacement of search entries;
evaluation-only records must never justify search cutoffs.

## Interfaces and development

### Validate and package macOS and Windows builds

Complete native macOS and Windows validation, then define release packaging,
CPU targets, and runtime requirements. Consider MSVC, universal macOS binaries,
and OpenBench worker portability separately.

### UCI features

Add MultiPV, score-bound and current-move reporting, Chess960, and optional
strength controls.
