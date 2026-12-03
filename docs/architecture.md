# Architecture

## Source layout

| Directory | Responsibility |
| --- | --- |
| [core](../src/core/) | Chess types, bitboards, and attack tables |
| [board](../src/board/) | Position state, move history, rules, and notation |
| [movegen](../src/movegen/) | Move generation, staged move ordering, and perft |
| [eval](../src/eval/) | Network loading, accumulators, and inference |
| [search](../src/search/) | Search, learned move ordering, limits, threads, and the transposition table |
| [uci](../src/uci/) | GUI commands, engine options, and search output |
| [cli](../src/cli/) | Command-line entry point and built-in benchmark |

## Positions and moves

`Board` owns the position and move history and handles special moves and draw
rules. Making a move updates the position, hash, and evaluation state; unmaking
restores the parent state.

`Generator` produces pseudo-legal moves, and `Board` checks their legality.
Search and perft share legal move traversal and make/unmake code.

## Evaluation

NNUE weights are loaded once at startup and shared unchanged by all workers.
`Board` owns and incrementally updates the evaluation accumulators. The evaluator
combines these with the shared weights to produce a score for the side to move.

## Search and threading

The UCI `Engine` owns the GUI's current position and turns `go` commands into
search requests. `ThreadPool` copies the position and limits to its workers
and starts the main worker. The command loop remains responsive while search
runs, including to `stop`.

Each `Worker` has its own board, search frames, root results, and move-ordering
history. With Lazy SMP, workers search the same root independently and share the
transposition table. Search deepens iteratively and retains results between
iterations for interrupted searches.

```mermaid
flowchart TD
    gui["GUI"] -->|UCI commands| engine["UCI engine"]
    engine -->|position and limits| pool["Thread pool"]
    pool --> main["Main worker"]
    pool --> helpers["Helper workers"]
    main <--> tt["Shared transposition table"]
    helpers <--> tt
    main -->|progress and result| reporter["Reporter / UCI writer"]
    reporter --> gui
```

The main worker starts and stops helper searches, waits for them to finish, and
selects the result to publish. Final best-move publication completes before the
pool becomes idle, so an immediate restart observes a completed search.

Search reports through the `Reporter` interface. The UCI `Writer` formats those
reports for the GUI.
