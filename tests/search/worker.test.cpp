#include "search/worker.hpp"

#include <array>

#include <gtest/gtest.h>

#include "board/board.hpp"
#include "eval/evaluation.hpp"
#include "search/limits.hpp"
#include "search/thread_pool.hpp"
#include "support/board_fixtures.hpp"
#include "support/search_fixture.hpp"

namespace search {

namespace {

class SearchWorkerTest : public SearchTest {
protected:
    void load_worker_board(const Board& board) { configure(board, Limits::max_depth); }

    bool worker_is_draw() { return position().is_draw(ply()); }

    void make_worker_move(Move move) {
        position().make(move);
        ++ply();
    }
};

} // namespace

TEST_F(SearchWorkerTest, NewSearchResetsAllFrames) {
    Board board{board_test::fen::start};
    load_worker_board(board);
    auto& frames = SearchTestAccess::frames(worker);
    for (auto& frame : frames) {
        frame.state.static_eval = 123;
        frame.state.excluded_move = Move{A2, A3};
        frame.state.real_move = true;
        frame.state.singular_search_active = true;
        frame.pv.update(Move{E2, E4}, PV{});
    }
    load_worker_board(board);
    EXPECT_EQ(frames[0].state.static_eval, eval::evaluate(board));
    for (int i = 1; i <= engine::max_search_ply; ++i)
        EXPECT_FALSE(frames[i].state.static_eval.has_value());
    for (int ply = 0; ply <= engine::max_search_ply; ++ply) {
        const auto& frame = frames[ply];
        EXPECT_EQ(frame.ply, ply);
        EXPECT_FALSE(frame.state.singular_search_active);
        EXPECT_TRUE(frame.pv.empty());
        EXPECT_FALSE(frame.state.real_move);
        EXPECT_TRUE(frame.state.excluded_move.is_null());
    }

    Board checked{"4k3/8/8/8/8/8/4Q3/4K3 b - - 0 1"};
    load_worker_board(checked);
    EXPECT_FALSE(frames[0].state.static_eval.has_value());
}

TEST_F(SearchWorkerTest, HelperDepthsFollowStaggeringSchedule) {
    constexpr std::array<std::array<bool, 8>, 4> expected{{
        {true, true, true, true, true, true, true, true},
        {true, true, false, true, false, true, false, true},
        {true, false, true, false, true, false, true, false},
        {true, false, false, true, true, false, false, true},
    }};

    ThreadPool helper_pool{expected.size(), reporter};
    for (size_t worker_id = 0; worker_id < expected.size(); ++worker_id) {
        const Worker& search_worker = SearchThreadTestAccess::worker(helper_pool, worker_id);
        for (int depth = 1; depth <= static_cast<int>(expected[worker_id].size()); ++depth) {
            EXPECT_EQ(SearchTestAccess::should_search_root_depth(search_worker, depth),
                      expected[worker_id][depth - 1])
                << "worker "
                << worker_id
                << ", depth "
                << depth;
        }
    }
}

TEST_F(SearchWorkerTest, RepeatedSearchesAgeMoveHistoriesAndPreserveContinuationHistory) {
    Board board{board_test::fen::start};
    load_worker_board(board);

    history().update_quiet_refutations(OrderingContext{}, Move(E2, E4));
    history().update_quiet_refutations(OrderingContext{}, Move(D2, D4));
    SearchTestAccess::counter_move_entry(history(), WHITE, PAWN, E4) = Move(G8, F6);
    SearchTestAccess::quiet_history_entry(history(), WHITE, E2, E4) = 9;
    SearchTestAccess::capture_history_entry(history(), WHITE, KNIGHT, E5, PAWN) = -257;
    SearchTestAccess::continuation_history_entry(history(), WHITE, PAWN, E4, KNIGHT, F6) = 16;

    SearchTestAccess::reset(worker);
    EXPECT_EQ(history().context_for(board, 0).primary_killer, NULL_MOVE);
    EXPECT_EQ(history().context_for(board, 0).secondary_killer, NULL_MOVE);
    EXPECT_EQ(SearchTestAccess::counter_move_entry(history(), WHITE, PAWN, E4), NULL_MOVE);
    EXPECT_EQ(SearchTestAccess::quiet_history_entry(history(), WHITE, E2, E4), 4);
    EXPECT_EQ(SearchTestAccess::capture_history_entry(history(), WHITE, KNIGHT, E5, PAWN), -128);
    EXPECT_EQ(SearchTestAccess::continuation_history_entry(history(), WHITE, PAWN, E4, KNIGHT, F6),
              16);

    SearchTestAccess::reset(worker);
    EXPECT_EQ(SearchTestAccess::quiet_history_entry(history(), WHITE, E2, E4), 2);
    EXPECT_EQ(SearchTestAccess::capture_history_entry(history(), WHITE, KNIGHT, E5, PAWN), -64);
    EXPECT_EQ(SearchTestAccess::continuation_history_entry(history(), WHITE, PAWN, E4, KNIGHT, F6),
              16);
}

TEST_F(SearchWorkerTest, RootPositionHistoryFeedsSearchRepetitionAfterSourceReset) {
    Board board(board_test::fen::corner_cycle);

    board.make(Move(A1, B1));
    board.make(Move(H8, G8));
    board.make(Move(B1, A1));
    board.make(Move(G8, H8));
    ASSERT_FALSE(board.is_draw());

    load_worker_board(board);
    board.load_fen(board_test::fen::start);

    make_worker_move(Move(A1, B1));
    EXPECT_FALSE(worker_is_draw());

    make_worker_move(Move(H8, G8));
    make_worker_move(Move(B1, A1));
    make_worker_move(Move(G8, H8));
    EXPECT_TRUE(worker_is_draw());
}

TEST_F(SearchWorkerTest, StoppedSearchReportsFallbackWithoutCompletingRootResult) {
    Board board{board_test::fen::quiet_black_to_move};
    load_worker_board(board);

    SearchThreadTestAccess::request_stop(thread);
    SearchThreadTestAccess::wake_for_search(thread);
    SearchThreadTestAccess::wait_for_idle(thread);

    const RootLine result = SearchTestAccess::accepted_result(worker);
    EXPECT_FALSE(result.completed);
    EXPECT_EQ(result.root_move, NULL_MOVE);
    EXPECT_EQ(result.depth, 0);
    EXPECT_TRUE(result.pv.empty());

    const auto& root_candidates = SearchTestAccess::root_candidates(worker);
    ASSERT_FALSE(root_candidates.empty());
    ASSERT_FALSE(reporter.progress.empty());
    const RootLine& final_line = reporter.progress.back();
    EXPECT_EQ(final_line.depth, 0);
    EXPECT_TRUE(final_line.pv.empty());
    ASSERT_EQ(reporter.best_moves.size(), 1U);
    EXPECT_EQ(reporter.best_moves.front(), root_candidates.front().root_move);
}

TEST_F(SearchWorkerTest, ExhaustedClockPublishesLegalIncompleteFallback) {
    Board board{board_test::fen::start};
    Limits limits;
    limits.wtime = Milliseconds{50};
    limits.btime = Milliseconds{50};
    limits.winc = Milliseconds{3000};
    worker.configure_search(board, limits, SearchClock::now());
    SearchThreadTestAccess::wake_for_search(thread);
    SearchThreadTestAccess::wait_for_idle(thread);

    EXPECT_EQ(worker.node_count(), 0U);
    EXPECT_FALSE(SearchTestAccess::accepted_result(worker).completed);
    ASSERT_EQ(reporter.best_moves.size(), 1U);
    EXPECT_TRUE(board.is_legal_move(reporter.best_moves.front()));
    ASSERT_FALSE(reporter.progress.empty());
    EXPECT_EQ(reporter.progress.back().depth, 0);
    EXPECT_FALSE(reporter.progress.back().completed);
}

TEST_F(SearchWorkerTest, SoleRootMoveSavesClockButPreservesExplicitDepth) {
    Board board{"1rb1r1k1/5ppQ/p3p1n1/q2pP1P1/2pP2B1/b1N1B2R/P1R3PP/6K1 b - - 4 25"};
    Limits limits;
    limits.wtime = Milliseconds{401929};
    limits.btime = Milliseconds{401929};
    limits.binc = Milliseconds{5000};
    worker.configure_search(board, limits, SearchClock::now());
    SearchTestAccess::search(worker);
    EXPECT_EQ(SearchTestAccess::root_candidates(worker).size(), 1U);
    EXPECT_EQ(SearchTestAccess::accepted_result(worker).depth, 1);
    EXPECT_TRUE(SearchTestAccess::accepted_result(worker).completed);
    EXPECT_EQ(SearchTestAccess::accepted_result(worker).root_move, Move(G8, F8));

    limits.depth = 4;
    worker.configure_search(board, limits, SearchClock::now());
    SearchTestAccess::search(worker);
    EXPECT_EQ(SearchTestAccess::accepted_result(worker).depth, 4);
    EXPECT_TRUE(SearchTestAccess::accepted_result(worker).completed);
}

} // namespace search
