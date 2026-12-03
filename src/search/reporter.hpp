#pragma once

#include <string_view>

#include "core/move.hpp"
#include "core/types.hpp"

namespace search {

struct RootLine;

// Caller-owned search-result sink; must outlive the pool and its workers.
// The main search worker invokes callbacks synchronously. Borrowed arguments are
// valid for the call only. Callbacks must not reenter pool lifecycle or state-locking
// operations (including wait() and is_searching()); final publication holds the
// worker's state lock. Exceptions escaping the worker thread terminate the process.
// Search supplies legal PVs rooted at root_move; reporters only format them.
class Reporter {
public:
    virtual ~Reporter() = default;

    virtual void report_progress(const RootLine& line, NodeCount nodes, Milliseconds time) = 0;
    virtual void report_best_move(Move move) = 0;
    virtual void report_diagnostic(std::string_view text) = 0;
};

} // namespace search
