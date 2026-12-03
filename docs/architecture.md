# Architecture

Latrunculi is a C++23 UCI chess engine with bitboard move generation,
HalfKP NNUE evaluation, and multithreaded principal variation search (PVS).
This guide maps the main modules and the state they own.

## Source layout

| Directory | What you'll find |
| --- | --- |
| [core](../src/core/) | Chess types, bitboards, and attack tables |
| [board](../src/board/) | Position state, make/unmake, rules, FEN, and notation |
| [movegen](../src/movegen/) | Pseudo-legal move generation and perft |
| [eval](../src/eval/) | HalfKP loading, accumulators, and scalar/AVX2 inference |
| [search](../src/search/) | Search, move ordering, the transposition table, limits, and threads |
| [uci](../src/uci/) | GUI commands, engine options, and search output |
| [cli](../src/cli/) | Command-line entry point and built-in benchmark |

## Positions and moves

[Board](../src/board/board.hpp) stores the position and the history needed
to undo moves.

- Pieces are stored in bitboards and an array indexed by square.
- Sliding-piece attacks use PEXT or
  [magic bitboard](https://chessprogramming.org/Magic_Bitboards) tables in
  [attacks_sliding.cpp](../src/core/attacks_sliding.cpp), selected by compiler
  target macros. BMI2 enables PEXT except on older AMD targets with slow PEXT.
- Make/unmake uses a stack of saved states, updating the Zobrist key and
  NNUE accumulators as pieces move.
- `Board` also handles castling, en passant, and draw detection.

[Generator](../src/movegen/generator.hpp) produces pseudo-legal moves,
and `Board` checks their legality. Search and perft use the same move
generation and make/unmake code.

## Evaluation

The [evaluation module](../src/eval/evaluation.cpp) updates accumulators, runs
inference, and adapts its output to a side-to-move score for search. The
[network loader](../src/eval/network.cpp) decodes immutable weights shared by
all workers. Each board-history entry owns both perspectives' accumulators;
make/unmake updates or restores them with the position.

Scalar and AVX2 kernels implement the same integer calculation, selected at
compile time. See the [network reference](../networks/README.md) for the
integration contract and score conversions.

SEE, capture ordering, and quiescence capture estimates share pawn=100 search
prices in [material_values.hpp](../src/board/material_values.hpp). These are
heuristics, not a positional evaluator or a rescaling of NNUE scores.
Low-material pruning guards use piece presence and count, independently of prices.

## Search

[Worker](../src/search/worker.hpp) handles search setup, limits, and results.
[Root search](../src/search/root_search.cpp) handles iterative deepening and
aspiration retries. [Recursive search](../src/search/search.cpp) implements
alpha-beta and quiescence, including pruning, reductions, and singular searches.
Each worker owns its per-ply search state and move-ordering history.

Search requests are plain `Limits` data. The pool normalizes numeric limits once
for each accepted request, then gives every worker an owned copy. UCI resolves
move strings before submission; normalization leaves root-move restrictions unchanged.

Search parameters are process-wide: compile-time defaults in normal builds and
mutable settings in tuning builds, assuming one active engine and pool per
process. Tuning updates require idle search and clear histories and the
transposition table before the next search.

The search uses:

- **Iterative deepening:** Each iteration starts with an
  [aspiration window](https://chessprogramming.org/Aspiration_Windows) around
  the previous score. If the result falls outside that window, the search
  widens it and tries again.
- **[Principal variation search](https://chessprogramming.org/Principal_Variation_Search):**
  At PV nodes, the first legal move gets a full alpha-beta window;
  later moves get a zero-window search and are searched again with the full
  window if they improve alpha.
- **Late move reductions:** Search later moves at a lower depth, then repeat
  at full depth if they improve alpha.
- **Null-move pruning:** Pass the turn in a reduced-depth search and cut off
  if the score still reaches beta.
- **Futility pruning:** Skip non-checking quiet moves at shallow depths when
  static evaluation plus a margin cannot improve alpha.
- **Move ordering:** The staged [Moves](../src/movegen/moves.hpp) stream
  tries the transposition-table move and promising captures, then uses killers,
  countermoves, and history scores for quiet moves. Capture ordering uses static
  exchange evaluation (SEE). Each worker's [history](../src/search/history.hpp)
  learns from searched-move outcomes to guide later ordering.
- **Quiescence:** At the depth limit, search continues through SEE-filtered
  captures and promotions, or all legal evasions when in check.

## Parallel search

[ThreadPool](../src/search/thread_pool.hpp) runs a main worker and optional
helpers as threads in the same process. The UCI [Engine](../src/uci/engine.hpp)
keeps reading commands while they search, so it can respond to `stop`. A pool
always has at least one thread, and destruction stops and joins all workers.
Workers own search policy, timing, and result preparation. The main worker decides
when to start and stop helpers through the pool and handles ponder/stop waits.
The native thread runs the worker and publishes its result under its state lock
before becoming idle.

The engine dispatches and parses UCI commands directly. Position and option
changes are prepared locally before committing them; `go` fills `Limits` and
resolves move strings before submitting the request to the pool.

Root candidates contain moves and ordering scores. Each worker keeps the best
PV for the current window attempt separately from its last accepted result.
The main worker waits for helpers through the pool before preparing the final
result. Progress is delivered through the reporter; the UCI writer formats
search-generated PVs without replaying them.

UCI and the built-in benchmark use the pool to clear or resize the hash table
and to clear histories together with the hash table. UCI rejects these operations
during search; internal pool calls require idle workers. Native-thread and worker
storage are internal to search; callers use the pool interface without including
their definitions.

```mermaid
flowchart TD
    pool["Thread pool"] --> main["Main worker"]
    pool --> helpers["Helper workers"]
    main <--> tt["Shared transposition table"]
    helpers <--> tt
```

The workers use [Lazy SMP](https://chessprogramming.org/Lazy_SMP): each
searches the same root position with its own `Board`, root lines, and
move-ordering state, while sharing the transposition table. Helpers stagger
their search depths to reduce duplicated work. The main worker stops the
helpers and chooses which result to report.

Results go through the [Reporter](../src/search/reporter.hpp) interface.
[Writer](../src/uci/writer.hpp) implements it for UCI output.
Tests also use custom reporters.

## Tests and tools

The [test suite](../tests/) includes unit tests organized by module and
randomized stress tests. Build and test commands are in the [README](../README.md#development).
