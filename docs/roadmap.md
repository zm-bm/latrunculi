# Engine Roadmap

Current experiment priorities, based on expected value and effort rather than
predicted Elo gains:

1. Adjust quiet-move reductions using history.
2. Learn static-evaluation corrections.
3. Refine LMR verification policy.

Possible improvements and investigations, grouped by area rather than priority.

## Search

### Adjust quiet-move reductions using history

Quiet history currently affects ordering and shallow pruning, while capture
history also adjusts LMR. Explore using quiet-history scores to reduce promising
late quiet moves less and poor ones more. Compare the decisions in Weiss and
Ethereal, adapting the adjustment to Latrunculi's history scale. Measure missed
moves, re-search cost, and playing strength; a lower re-search rate alone does
not establish an improvement.

### Learn static-evaluation corrections

Explore correction history: learn recurring differences between static
evaluation and search results, then use those corrections in evaluation-based
search decisions. Weiss provides a reference implementation. Keep cached raw
evaluations distinct from learned corrections and account for search bounds
when selecting updates. Test whether better pruning decisions justify the
added state and runtime cost.

### Refine LMR verification policy

At PV nodes, a reduced search that beats alpha currently proceeds directly to
a full-depth, full-window search. Test an intermediate full-depth, null-window
verification to determine whether it filters out enough unsuccessful attempts
to justify the extra search. Ethereal provides a reference implementation.

Separately, explore adapting verification depth to the reduced search result.
Measure decision quality and total cost, including false cutoffs and later
re-searches. Test independently of quiet-history LMR changes and reassess after
those changes, since they alter which moves need verification.

### Refine deferred-capture placement

Explore whether deferred captures should precede quiet moves with poor history.
A zero-score split increased cold search cost without a clear warm-search
benefit. A better boundary or rationale is needed before another trial; the
policy has not been strength-tested.

### Simplify final-result and progress reporting

Consider returning the selected `RootLine` from `Worker::search()` instead of
only its move. Keep result selection free of reporting side effects, then
publish final search information, best move, and diagnostics together under
the thread state lock before idle becomes visible. Preserve helper shutdown,
legal fallback moves, and ponder/infinite waits.

Separately, evaluate reporting only completed iterations plus an unconditional
final summary. This could remove root-improvement reporting and its duplicate
suppression state, but would delay useful feedback during long iterations.
Provisional improvements from an interrupted iteration are not necessarily
included in the accepted final result, so final publication does not replace
that feedback. Consider throttled provisional updates if interactive analysis
needs them. Keep reporting policy separate from whether incomplete iterations
can supply the final move.

### Separate the TT interface from its storage

Keep records, probe/store operations, and the writer handle accessible to
consumers, while encapsulating `TTEntry`, `TTCluster`, and generation encoding.
Preserve compact layout, atomic access, replacement semantics, and hot-path cost.

## Evaluation and endgames

### Syzygy tablebases

Add optional WDL/DTZ probing using user-supplied tablebase files.

### Diagnose endgame errors with tablebases

Compare engine choices with external tablebase WDL/DTZ results to identify
recurring errors in low-material positions, accounting for the fifty-move rule.

### Add a KPK bitbase

Add a compact built-in bitbase for king-and-pawn versus king endings, with
correct side-to-move, promotion, and fifty-move handling.

### Recognize wrong-bishop rook-pawn draws

Recognize drawn king, bishop, and rook-pawn versus king positions using king
placement, bishop color, side to move, and promotion threats.

## Performance and parallelism

### Optimize NNUE inference for ARM64

After validating portable ARM64 builds, investigate NEON inference kernels.
Require exact agreement with the scalar implementation and measure search
performance.

### Reduce SEE cost and unnecessary calls

Capture ordering uses material and history scores, with threshold SEE deferred
until selection. Capture history also adjusts main-search SEE thresholds and
LMR; capture evasions use material scoring without SEE.

Profile the remaining exchange-loop cost before attempting further rewrites.
Avoid scoring the already-searched TT move when it cannot be selected again.
Preserve ordering and ties, inclusive thresholds, promotion and en passant
handling, king-recapture rules, and the existing non-king pin model.

### Reduce move-picker scanning

Reduce repeated scanning when selecting quiet moves and deferred captures,
preserving move order, scoring-time history snapshots, and ties. The selector
already compares scores before testing eligibility; profile the remaining scans
before adding sorting or cached selection state.

### Store evaluation-only TT entries

Explore storing static evaluations without searched bounds. Weigh saved
evaluation work against extra table traffic and displacement of search entries;
evaluation-only records must never justify search cutoffs.

## Interfaces and development

### Validate and package macOS and Windows builds

Complete native macOS and Windows validation, then define release packaging,
CPU targets, and runtime requirements.

Consider MSVC support separately, including compiler intrinsics, target-feature
macros, AVX2 compilation, and network embedding. Universal macOS binaries and
OpenBench worker portability remain separate work.

### UCI features

Add MultiPV, score-bound and current-move reporting, Chess960, and optional
strength controls.
