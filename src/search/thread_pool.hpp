#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <vector>

#include "core/types.hpp"
#include "search/instrumentation.hpp"
#include "search/limits.hpp"
#include "search/reporter.hpp"

class Board;
class SearchThreadTestAccess;

namespace search {

class Thread;
class Worker;
struct RootLine;

// One active engine/pool per process: the TT and search parameters are shared.
// External lifecycle and configuration calls must be serialized by the caller.
// A pool has at least one thread; starting searches and changing configuration
// require idle workers. Destruction stops and joins all workers.
// Workers may request a stop, and progress may be queried during search.
// Structural observations require no concurrent external resize or destruction.
class ThreadPool {
public:
    ThreadPool() = delete;
    ThreadPool(size_t thread_count, Reporter& reporter);
    ~ThreadPool();
    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    // Search lifecycle.
    void start_search(const Board& root_board, Limits limits);
    void request_stop();
    void leave_pondering() noexcept;
    void wait();

    // Cache maintenance requires idle workers.
    void clear_hash();
    void resize_hash(std::size_t megabytes);
    // Clear worker histories and the TT, retaining current parameters.
    void clear_search_state();

    // Worker configuration.
    void resize(size_t thread_count);
    size_t thread_count() const;

    // Search progress and results.
    bool is_searching() const;
    NodeCount nodes_searched() const;

    friend class Worker;
    friend class ::SearchThreadTestAccess;

private:
    // Search thread 0 is the main worker; others are helpers.
    std::vector<std::unique_ptr<Thread>> threads;

    // Non-owning, lifetime-bound result sink. The caller must keep it alive for
    // the entire lifetime of the pool and its workers.
    Reporter& reporter;

    // Mutable mode for the current search. The accepted Limits retains
    // the initial request; ponderhit only transitions this runtime flag.
    std::atomic<bool> pondering{false};

    // Helper worker control.
    void start_helper_searches();
    void stop_helper_searches();

    // Ponder lifecycle.
    bool is_pondering() const noexcept;
    void wait_while_pondering() const noexcept;

    // Worker results and diagnostics.
    RootLine select_root_result(RootLine fallback) const;
    Instrumentation<> aggregate_instrumentation() const;
};

} // namespace search
