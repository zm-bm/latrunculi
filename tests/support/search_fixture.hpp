#pragma once

#include <optional>
#include <string_view>
#include <type_traits>
#include <vector>

#include <gtest/gtest.h>

#include "board/notation.hpp"
#include "movegen/moves.hpp"
#include "search/tt.hpp"
#include "support/search_reporter.hpp"
#include "support/search_test_access.hpp"
#include "support/search_thread_test_access.hpp"

namespace search {

using NodeType = SearchTestAccess::NodeType;

// Own the reporter longer than the pool; direct worker calls leave its native thread idle.
class SearchTest : public ::testing::Test {
protected:
    RecordingSearchReporter reporter;
    ThreadPool pool{1, reporter};
    Thread& thread{SearchThreadTestAccess::thread(pool)};
    Worker& worker{SearchThreadTestAccess::worker(thread)};
    Limits limits;
    int current_ply{0};

    void SetUp() override { tt.clear(); }

    void load(const Board& board, int depth = 4) {
        tt.clear();
        history().clear();
        configure(board, depth);
    }

    // Retain the TT and age existing history as a new search would.
    void configure(const Board& board, int depth = 4) {
        limits.depth = depth;
        worker.configure_search(board, limits, SearchClock::now());
        SearchTestAccess::reset(worker);
        current_ply = 0;
    }

    Board& position() { return SearchTestAccess::board(worker); }
    int& ply() { return current_ply; }
    History& history() { return SearchTestAccess::history(worker); }

    Score search(Score alpha, Score beta, int depth) {
        return SearchTestAccess::alphabeta<NodeType::NonPv>(worker, alpha, beta, depth, ply());
    }

    void load_after_null(const Board& parent, int depth) {
        Board board = parent;
        board.make_null();
        load(board, depth);
        ply() = 1;
        ASSERT_TRUE(position().previous_move().is_null());
        ASSERT_TRUE(position().can_unmake());
    }

    Score pv_search(Score alpha, Score beta, int depth, PV& pv) {
        const Score value =
            SearchTestAccess::alphabeta<NodeType::Pv>(worker, alpha, beta, depth, ply());
        pv = SearchTestAccess::frames(worker)[ply()].pv;
        return value;
    }

    Move find_move(std::string_view move_string) { return parse_uci_move(position(), move_string); }

    template <typename Fn>
    auto with_move(Move move, Fn&& fn) {
        using Result = std::invoke_result_t<Fn&>;
        position().make(move);
        ++ply();
        if constexpr (std::is_void_v<Result>) {
            fn();
            position().unmake();
            --ply();
        } else {
            Result result = fn();
            position().unmake();
            --ply();
            return result;
        }
    }

    template <typename Fn>
    void with_null_move(Fn&& fn) {
        position().make_null();
        ++ply();
        fn();
        position().unmake_null();
        --ply();
    }

    std::vector<Move> ordered_moves(Move tt_move = NULL_MOVE) {
        std::vector<Move> moves;
        const auto context = history().context_for(position(), ply(), tt_move);
        auto picker = movegen::MainSearchMoves(position(), history(), context);
        for (Move move = picker.next(); !move.is_null(); move = picker.next())
            moves.push_back(move);
        return moves;
    }

    void store_child(Move move, Score score, int depth, TTBound bound = TTBound::Exact) {
        with_move(move, [&] {
            tt.store(tt.probe(position().tt_key(), ply()), NULL_MOVE, score, depth, bound);
        });
    }

    PositionKey null_child_key() {
        Board copy{position().to_fen()};
        copy.make_null();
        return copy.tt_key();
    }

    PositionKey descendant_null_key(Move move) {
        Board copy{position().to_fen()};
        copy.make(move);
        copy.make_null();
        return copy.tt_key();
    }

    std::optional<TTRecord> record() const {
        return tt.probe(SearchTestAccess::board(worker).tt_key(), current_ply).record;
    }

    int quiet_history(Move move) {
        return SearchTestAccess::quiet_history_entry(
            history(),
            position().side_to_move(),
            move.from(),
            move.to());
    }

    int continuation_history(Color prev_c, PieceType prev_piece, Square prev_to, Move move) {
        return SearchTestAccess::continuation_history_entry(
            history(),
            prev_c,
            prev_piece,
            prev_to,
            position().piece_type_on(move.from()),
            move.to());
    }

#if LATRUNCULI_SEARCH_STATS
    const Counters& counters() { return SearchTestAccess::instrumentation(worker).raw_counters(); }
#endif
};

} // namespace search
