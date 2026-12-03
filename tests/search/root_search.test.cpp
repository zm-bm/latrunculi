#include <algorithm>
#include <array>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "board/board.hpp"
#include "eval/evaluation.hpp"
#include "search/search_state.hpp"
#include "search/tt.hpp"
#include "support/board_fixtures.hpp"
#include "support/search_fixture.hpp"

namespace search {

namespace {

PV pv_for(Move first, Move second = NULL_MOVE) {
    PV child;
    if (!second.is_null()) {
        PV empty;
        child.update(second, empty);
    }
    PV pv;
    pv.update(first, child);
    return pv;
}

class RootSearchTest : public SearchTest {
protected:
    void load(const Board& board, int depth = 4) {
        tt.clear();
        configure(board, depth);
    }

    RootLine& result() { return SearchTestAccess::accepted_result(worker); }
    std::vector<RootCandidate>& candidates() { return SearchTestAccess::root_candidates(worker); }

    void build_candidates() { SearchTestAccess::build_root_candidates(worker); }

    void root_search() {
        build_candidates();
        SearchTestAccess::search_root(worker);
    }

    int progress_count(int depth) const {
        return static_cast<int>(
            std::ranges::count_if(reporter.progress, [depth](const RootLine& line) {
                return line.depth == depth;
            }));
    }
};

} // namespace

TEST_F(RootSearchTest, SearchesDrawnRootForLegalMove) {
    Board board{board_test::fen::kings_only};
    load(board, 1);
    ASSERT_TRUE(position().is_draw());

    SearchTestAccess::search(worker);
    EXPECT_EQ(result().value, scores::draw);
    EXPECT_TRUE(result().completed);
    EXPECT_TRUE(position().is_legal_move(result().root_move));
    EXPECT_GT(worker.node_count(), 1U);
}

TEST_F(RootSearchTest, DoesNotStoreRootPositionInTt) {
    Board board{board_test::fen::start};
    load(board, 1);
    const PositionKey root_key = position().tt_key();

    root_search();
    EXPECT_FALSE(tt.probe(root_key, 0).record.has_value());
}

TEST_F(RootSearchTest, ResearchesLateRootAlphaImprovement) {
    Board board{"k7/4r3/8/8/8/3Q4/4p3/K7 w - - 0 1"};
    load(board, 1);
    build_candidates();

    const Move first = find_move("d3e2");
    const Move winning = find_move("d3d8");
    ASSERT_FALSE(first.is_null());
    ASSERT_FALSE(winning.is_null());

    const auto first_it =
        std::find_if(candidates().begin(), candidates().end(), [&](const RootCandidate& line) {
            return line.root_move == first;
        });
    const auto winning_it =
        std::find_if(candidates().begin(), candidates().end(), [&](const RootCandidate& line) {
            return line.root_move == winning;
        });
    ASSERT_NE(first_it, candidates().end());
    ASSERT_NE(winning_it, candidates().end());
    const RootCandidate first_line = *first_it;
    const RootCandidate winning_line = *winning_it;
    candidates() = {first_line, winning_line};

    const auto best = SearchTestAccess::search_root_window(worker, 1, 1, -scores::inf, scores::inf);
    ASSERT_TRUE(best);
    EXPECT_EQ(best->root_move, winning);
    EXPECT_GT(candidates()[1].value, candidates()[0].value);
    EXPECT_EQ(progress_count(1), 2);

#if LATRUNCULI_SEARCH_STATS
    EXPECT_GT(counters().pvs_researches[1], 0U);
#endif

    // Reuse the same child storage for a full search followed by a failed scout.
    candidates() = {winning_line, first_line};
    auto& child = SearchTestAccess::frames(worker)[1];
    child.pv = pv_for(Move(E2, E4), Move(E7, E5));
    const auto repeated =
        SearchTestAccess::search_root_window(worker, 1, 1, -scores::inf, scores::inf);
    ASSERT_TRUE(repeated);
    EXPECT_LT(candidates()[1].value, candidates()[0].value);
    EXPECT_EQ(*repeated, *best);
    EXPECT_TRUE(child.pv.empty());
}

TEST_F(RootSearchTest, BuildsLegalRootCandidates) {
    Board board{board_test::fen::start};
    load(board, 1);

    int expected = 0;
    for (Move move : board_test::pseudo_legal_moves(position())) {
        if (position().is_legal_pseudo_move(move))
            ++expected;
    }

    build_candidates();
    ASSERT_EQ(candidates().size(), static_cast<std::size_t>(expected));
    for (const RootCandidate& line : candidates()) {
        EXPECT_TRUE(position().is_legal_pseudo_move(line.root_move));
        EXPECT_EQ(line.value, -scores::inf);
    }
}

TEST_F(RootSearchTest, CompletesOrdersAndPublishesPV) {
    Board board{board_test::fen::start};
    load(board, 2);

    SearchTestAccess::search(worker);

    ASSERT_TRUE(result().completed);
    ASSERT_TRUE(position().is_legal_move(result().root_move));
    ASSERT_EQ(result().depth, 2);
    ASSERT_EQ(result().pv.size(), 2);
    EXPECT_EQ(result().pv.front(), result().root_move);
    ASSERT_FALSE(candidates().empty());
    EXPECT_EQ(candidates().front().root_move, result().root_move);
    EXPECT_EQ(candidates().front().value, result().value);
    for (std::size_t i = 1; i < candidates().size(); ++i)
        EXPECT_FALSE(is_better_root_candidate(candidates()[i], candidates()[i - 1]));
}

TEST(RootCandidateTest, OrdersScoresAndTiesWithoutReorderingUnsearchedMoves) {
    std::array candidates{
        RootCandidate{Move(H2, H3)},
        RootCandidate{Move(E2, E4), 10},
        RootCandidate{Move(A2, A3)},
        RootCandidate{Move(D2, D4), 10},
        RootCandidate{Move(G1, F3), 20},
        RootCandidate{Move(B1, C3), -10},
    };
    std::stable_sort(candidates.begin(), candidates.end(), is_better_root_candidate);

    const std::array expected{
        Move(G1, F3),
        Move(D2, D4),
        Move(E2, E4),
        Move(B1, C3),
        Move(H2, H3),
        Move(A2, A3),
    };
    for (std::size_t i = 0; i < expected.size(); ++i)
        EXPECT_EQ(candidates[i].root_move, expected[i]);
}

TEST_F(RootSearchTest, ScoutTieRetainsFullWindowResult) {
    load(Board{board_test::fen::start}, 1);
    const Move first = find_move("e2e4");
    const Move second = find_move("d2d4");
    ASSERT_LT(second.bits, first.bits);
    candidates() = {{first}};
    const auto best = SearchTestAccess::search_root_window(worker, 1, 1, -scores::inf, scores::inf);
    ASSERT_TRUE(best);

    position().make(second);
    tt.store(tt.probe(position().tt_key(), 1), NULL_MOVE, -best->value, 0, TTBound::LowerBound);
    position().unmake();
    candidates() = {{first}, {second}};
    const auto tied = SearchTestAccess::search_root_window(worker, 1, 1, -scores::inf, scores::inf);
    ASSERT_TRUE(tied);
    EXPECT_EQ(*tied, *best);
    EXPECT_EQ(candidates()[1].value, best->value - 1);
}

TEST_F(RootSearchTest, SuppressesOnlyIdenticalProgressReports) {
    Board board{board_test::fen::start};
    load(board, 2);

    RootLine line{
        .root_move = Move(E2, E4),
        .value = 20,
        .depth = 1,
        .completed = true,
        .pv = pv_for(Move(E2, E4)),
    };

    SearchTestAccess::report_root_progress(worker, line);
    SearchTestAccess::report_root_progress(worker, line);
    EXPECT_EQ(progress_count(1), 1);

    ++line.value;
    SearchTestAccess::report_root_progress(worker, line);
    line.pv = pv_for(Move(E2, E4), Move(E7, E5));
    SearchTestAccess::report_root_progress(worker, line);
    line.depth = 2;
    SearchTestAccess::report_root_progress(worker, line);

    EXPECT_EQ(progress_count(1), 3);
    EXPECT_EQ(progress_count(2), 1);
}

TEST_F(RootSearchTest, CompletedIterationReportsAllNodesEvenWhenPvIsUnchanged) {
    Board board{board_test::fen::start};
    load(board, 1);
    root_search();

    ASSERT_GE(reporter.progress.size(), 2U);
    const auto last = reporter.progress.size() - 1;
    EXPECT_EQ(reporter.progress[last], reporter.progress[last - 1]);
    EXPECT_GT(reporter.progress_nodes[last], reporter.progress_nodes[last - 1]);
    EXPECT_EQ(reporter.progress_nodes[last], worker.node_count());
}

TEST_F(RootSearchTest, WidensAspirationWindowAfterFailLowAndFailHigh) {
    struct Case {
        const char* name;
        Score previous;
        bool fail_low;
    };

    constexpr std::array cases{
        Case{"fail high", -1000, false},
        Case{"fail low", 1000, true},
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.name);
        Board board{board_test::fen::start};
        load(board, 1);
        build_candidates();

        ASSERT_TRUE(SearchTestAccess::search_root_depth(worker, 1, tc.previous));
        EXPECT_TRUE(result().completed);
        EXPECT_TRUE(position().is_legal_move(result().root_move));
        EXPECT_EQ(result().depth, 1);
        ASSERT_FALSE(result().pv.empty());
        EXPECT_EQ(result().pv.front(), result().root_move);

#if LATRUNCULI_SEARCH_STATS
        if (tc.fail_low) {
            EXPECT_GT(counters().aspiration_fail_lows, 0U);
            EXPECT_EQ(counters().aspiration_fail_highs, 0U);
        } else {
            EXPECT_GT(counters().aspiration_fail_highs, 0U);
            EXPECT_EQ(counters().aspiration_fail_lows, 0U);
        }
#endif
    }
}

TEST_F(RootSearchTest, ReducedAspirationRetryPublishesNominalDepth) {
    Board board{board_test::fen::start};
    load(board, 3);
    build_candidates();

    ASSERT_TRUE(SearchTestAccess::search_root_depth(worker, 3, -1000));
    EXPECT_TRUE(result().completed);
    EXPECT_EQ(result().depth, 3);

#if LATRUNCULI_SEARCH_STATS
    EXPECT_GT(counters().aspiration_fail_highs, 0U);
#endif
}

TEST_F(RootSearchTest, StoppedAspirationPreservesLastAcceptedResult) {
    Board board{board_test::fen::start};
    load(board, 2);
    build_candidates();
    ASSERT_TRUE(SearchTestAccess::search_root_depth(worker, 1, eval::evaluate(position())));
    const RootLine accepted = result();

    SearchThreadTestAccess::request_stop(thread);
    EXPECT_FALSE(SearchTestAccess::search_root_window(worker, 2, 2, -scores::inf, scores::inf));
    EXPECT_FALSE(SearchTestAccess::search_root_depth(worker, 2, accepted.value));
    EXPECT_EQ(result(), accepted);
    EXPECT_EQ(progress_count(2), 0);
}

TEST_F(RootSearchTest, HandlesMateInOneCheckmateAndStalemate) {
    struct Case {
        const char* fen;
        Score value;
        const char* move;
        std::size_t pv_size;
    };

    constexpr std::array cases{
        Case{"7R/8/8/8/8/1K6/8/1k6 w - - 0 1", scores::mate - 1, "h8h1", 1},
        Case{"7k/8/5KQ1/8/8/8/8/8 w - - 98 1", scores::mate - 1, "g6g7", 1},
        Case{"7k/8/5KQ1/8/8/8/8/8 w - - 99 1", scores::mate - 1, "g6g7", 1},
        Case{"7k/6Q1/6K1/8/8/8/8/8 b - - 0 1", -scores::mate, "none", 0},
        Case{board_test::fen::stalemate, scores::draw, "none", 0},
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.fen);
        Board board{tc.fen};
        load(board, 2);
        SearchTestAccess::search(worker);

        const RootLine& accepted = result();
        EXPECT_TRUE(accepted.completed);
        EXPECT_EQ(accepted.value, tc.value);
        EXPECT_EQ(accepted.root_move.str(), tc.move);
        EXPECT_EQ(accepted.pv.size(), tc.pv_size);
    }
}

TEST_F(RootSearchTest, TakesLooseRookAtDepthOne) {
    Board board{"k7/8/8/8/8/8/4r3/K2Q4 w - - 0 1"};
    load(board, 1);

    const Score static_score = eval::evaluate(board);
    SearchTestAccess::search(worker);
    EXPECT_GT(result().value, static_score);
    EXPECT_EQ(result().root_move.str(), "d1e2");
}

TEST_F(RootSearchTest, StoppedSearchPreservesLastCompletedDepth) {
    Board board{board_test::fen::start};
    limits.depth = 8;
    limits.nodes = 100;

    SearchThreadTestAccess::start_search(thread, board, limits);
    SearchThreadTestAccess::wait_for_idle(thread);

    const RootLine& accepted = result();
    ASSERT_TRUE(accepted.has_completed_depth());
    EXPECT_TRUE(accepted.usable_root_move());
    EXPECT_LT(accepted.depth, limits.depth);
    ASSERT_FALSE(accepted.pv.empty());
    EXPECT_EQ(accepted.pv.front(), accepted.root_move);
}

} // namespace search
