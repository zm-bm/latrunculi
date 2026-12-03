#include "search/history.hpp"
#include "search/history_learning.hpp"
#include "search/parameters.hpp"

#include <type_traits>

#include <gtest/gtest.h>

#include "support/board_fixtures.hpp"
#include "support/search_fixture.hpp"

namespace search {

static_assert(!std::is_copy_constructible_v<HistoryLearning>);
static_assert(!std::is_move_constructible_v<HistoryLearning>);

TEST(HistoryTest, QuietScoresCombineBaseAndContinuation) {
    History history;
    const Board board;
    const OrderingContext positive{
        .side = BLACK,
        .previous_key = OrderingContext::make_previous_key(WHITE, PAWN, E4)};
    const OrderingContext negative{
        .side = WHITE,
        .previous_key = OrderingContext::make_previous_key(BLACK, BISHOP, D4)};
    const OrderingContext other_previous{
        .side = BLACK,
        .previous_key = OrderingContext::make_previous_key(WHITE, PAWN, D4)};
    const Move knight{G8, F6}, pawn{E2, E3};
    history.update_quiet(positive, board, knight, 9);
    history.update_quiet(negative, board, pawn, -9);
    EXPECT_EQ(history.base_quiet_score(BLACK, knight), 9);
    EXPECT_EQ(history.base_quiet_score(WHITE, pawn), -9);
    EXPECT_EQ(history.quiet_score(positive, board, knight), 18);
    EXPECT_EQ(history.quiet_score(positive, KNIGHT, knight), 18);
    EXPECT_EQ(history.quiet_score(negative, board, pawn), -18);
    EXPECT_EQ(history.quiet_score(negative, PAWN, pawn), -18);
    EXPECT_EQ(history.base_quiet_score(WHITE, knight), 0);
    EXPECT_EQ(history.quiet_score(other_previous, board, knight), 9);

    history.update_quiet(positive, board, knight, History::QuietMaxScore);
    history.update_quiet(negative, board, pawn, -History::QuietMaxScore);
    EXPECT_EQ(history.base_quiet_score(BLACK, knight), History::QuietMaxScore);
    EXPECT_EQ(history.base_quiet_score(WHITE, pawn), -History::QuietMaxScore);
    EXPECT_EQ(history.quiet_score(positive, board, knight), 2 * History::QuietMaxScore);
    EXPECT_EQ(history.quiet_score(negative, board, pawn), -2 * History::QuietMaxScore);
}

TEST(HistoryTest, CaptureScoresPreserveGravityAndBounds) {
    History history;
    const Board white{"7k/8/8/4p3/8/3N4/8/7K w - - 0 1"};
    const Board black{"r6k/8/8/8/8/Q7/8/7K b - - 0 1"};
    const Move white_move{D3, E5}, black_move{A8, A3};
    for (int i = 0; i < 3; ++i) {
        history.update_capture(white, white_move, 256);
        history.update_capture(black, black_move, -256);
    }
    EXPECT_EQ(history.capture_score(white, white_move), 757);
    EXPECT_EQ(history.capture_score(WHITE, KNIGHT, E5, PAWN), 757);
    EXPECT_EQ(history.capture_score(black, black_move), -757);
    EXPECT_EQ(history.capture_score(BLACK, ROOK, A3, QUEEN), -757);
    EXPECT_EQ(SearchTestAccess::capture_history_entry(history, WHITE, KNIGHT, E5, BISHOP), 0);
    history.update_capture(white, white_move, History::CaptureMaxScore);
    history.update_capture(black, black_move, -History::CaptureMaxScore);
    EXPECT_EQ(history.capture_score(white, white_move), History::CaptureMaxScore);
    EXPECT_EQ(history.capture_score(black, black_move), -History::CaptureMaxScore);
}

TEST(HistoryLearningTest, PreservesDepthBonusesAndQuietPenaltyDivision) {
    History history;
    const Board board{"7k/8/8/b1p1b3/Q7/3N4/6P1/7K w - - 0 1"};
    const OrderingContext context = history.context_for(board, 0);
    Instrumentation<> stats;
    HistoryLearning learning(board, history, context, 40, stats);
    const Move king{H1, G1}, pawn{G2, G3}, capture{D3, C5}, cutoff{A4, B4};
    learning.record_non_cutoff(king, false, false);
    learning.record_non_cutoff(pawn, false, false);
    learning.record_non_cutoff(capture, true, false);
    learning.learn_from_cutoff(cutoff, false);

    EXPECT_EQ(history.base_quiet_score(WHITE, cutoff), 1024);
    // Divide depth squared before clamping: 1600 / 2 is 800, not 1024 / 2.
    EXPECT_EQ(history.base_quiet_score(WHITE, king), -800);
    EXPECT_EQ(history.base_quiet_score(WHITE, pawn), -800);
    EXPECT_EQ(
        history.capture_score(board, capture),
        -default_parameters.capture_learning_rate * default_parameters.capture_depth_squared_limit);

    history.clear();
    stats.reset();
    HistoryLearning bounded(board, history, context, 4, stats);
    for (int i = 0; i < 32; ++i) {
        bounded.record_non_cutoff(king, false, false);
        bounded.record_non_cutoff(capture, true, false);
    }
    const Move extra_capture{D3, E5};
    bounded.record_non_cutoff(pawn, false, false);
    bounded.record_non_cutoff(extra_capture, true, false);
    bounded.learn_from_cutoff(cutoff, false);
    EXPECT_LT(history.base_quiet_score(WHITE, king), 0);
    EXPECT_LT(history.capture_score(board, capture), 0);
    EXPECT_EQ(history.base_quiet_score(WHITE, pawn), 0);
    EXPECT_EQ(history.capture_score(board, extra_capture), 0);
#if LATRUNCULI_SEARCH_STATS
    EXPECT_EQ(stats.raw_counters().quiet_penalty_candidates, 32U);
    EXPECT_EQ(stats.raw_counters().quiet_penalty_updates, 32U);
#endif
}

TEST(HistoryTest, QuietRefutationsRotateAndReplace) {
    History history;
    const Board board;
    const OrderingContext first_context{
        .side = BLACK,
        .previous_key = OrderingContext::make_previous_key(WHITE, PAWN, E4)};
    const OrderingContext second_context{
        .side = BLACK,
        .previous_key = OrderingContext::make_previous_key(WHITE, PAWN, D4)};
    const Move first{C2, C4}, second{D2, D4}, third{E2, E4}, other_ply{G2, G3};
    history.update_quiet_refutations(first_context, first);
    EXPECT_EQ(history.context_for(board, 0).primary_killer, first);
    EXPECT_EQ(history.context_for(board, 0).secondary_killer, NULL_MOVE);
    history.update_quiet_refutations(second_context, second);
    EXPECT_EQ(SearchTestAccess::counter_move_entry(history, first_context), first);
    EXPECT_EQ(SearchTestAccess::counter_move_entry(history, second_context), second);
    history.update_quiet_refutations(first_context, third);
    EXPECT_EQ(history.context_for(board, 0).primary_killer, third);
    EXPECT_EQ(history.context_for(board, 0).secondary_killer, second);
    EXPECT_FALSE(history.is_killer(first, 0));
    EXPECT_EQ(SearchTestAccess::counter_move_entry(history, first_context), third);
    EXPECT_EQ(SearchTestAccess::counter_move_entry(history, second_context), second);

    // An unchanged primary killer must still replace another counter key.
    history.update_quiet_refutations(second_context, third);
    EXPECT_EQ(history.context_for(board, 0).secondary_killer, second);
    EXPECT_EQ(SearchTestAccess::counter_move_entry(history, second_context), third);
    auto other_context = first_context;
    other_context.ply = 1;
    history.update_quiet_refutations(other_context, other_ply);
    EXPECT_EQ(history.context_for(board, 1).primary_killer, other_ply);
    EXPECT_EQ(history.context_for(board, 0).primary_killer, third);
}

using SearchHistoryTest = SearchTest;

TEST_F(SearchHistoryTest, QuietCutoffWithoutRealPreviousMoveSkipsContextUpdates) {
    const auto run_case = [&](bool after_null) {
        Board board{board_test::fen::start};
        load(board, 2);
        const auto test = [&] {
            const Move cutoff = ordered_moves().front();
            store_child(cutoff, -200, 1);
            EXPECT_EQ(search(-200, 100, 2), 200);
            EXPECT_EQ(SearchTestAccess::counter_move_entry(history(), WHITE, PAWN, E4), NULL_MOVE);
            EXPECT_EQ(continuation_history(WHITE, PAWN, E4, cutoff), 0);
        };
        if (after_null)
            with_null_move(test);
        else
            test();
    };

    run_case(false);
    run_case(true);
}

TEST_F(SearchHistoryTest, CaptureCutoffSkipsShallowRewardsAndPenalizesEarlierNonCutoffs) {
    struct Case {
        int depth;
        int penalty;
        int reward;
    };
    for (const auto& tc : {Case{1, -16, 0}, Case{2, -64, 0}, Case{3, -144, 144}}) {
        SCOPED_TRACE(tc.depth);
        Board board{"7k/8/8/2p1p3/5p2/3N4/6P1/4K3 b - - 0 1"};
        board.make(Move(H8, G8));
        load(board, tc.depth);
        const auto moves = ordered_moves();
        ASSERT_GE(moves.size(), 3U);
        ASSERT_TRUE(position().is_capture(moves[0]));
        ASSERT_TRUE(position().is_capture(moves[1]));
        tt.store(tt.probe(position().tt_key(), ply()), NULL_MOVE, 0, 0, TTBound::UpperBound, 0);
        store_child(moves[0], 0, tc.depth - 1);
        store_child(moves[1], -200, tc.depth - 1);
        EXPECT_EQ(search(-200, 100, tc.depth), 200);
        EXPECT_EQ(history().capture_score(position(), moves[0]), tc.penalty);
        EXPECT_EQ(history().capture_score(position(), moves[1]), tc.reward);
        EXPECT_EQ(history().capture_score(position(), Move(D3, F4)), 0);
        EXPECT_EQ(history().context_for(position(), ply()).primary_killer, NULL_MOVE);
        EXPECT_EQ(history().context_for(position(), ply()).counter_move, NULL_MOVE);
    }
}

TEST_F(SearchHistoryTest, CaptureHistorySkipsPromotionsEvasionsAndQuiescenceUpdates) {
    const auto cutoff = [&](const Board& board, Move move) {
        load(board, 3);
        tt.store(tt.probe(position().tt_key(), ply()), move, 0, 0, TTBound::UpperBound, 0);
        store_child(move, -200, 2);
        EXPECT_EQ(search(-200, 100, 3), 200);
        EXPECT_EQ(history().context_for(position(), ply()).primary_killer, NULL_MOVE);
        EXPECT_EQ(history().context_for(position(), ply()).counter_move, NULL_MOVE);
    };
    cutoff(Board{"4k2r/6P1/8/8/8/8/8/K7 w - - 0 1"}, Move(G7, H8, MOVE_PROM, QUEEN));
    EXPECT_EQ(SearchTestAccess::capture_history_entry(history(), WHITE, PAWN, H8, ROOK), 0);
    cutoff(Board{"1r5k/8/8/8/1b6/P7/2N5/1Q2K3 w - - 0 1"}, Move(A3, B4));
    EXPECT_EQ(SearchTestAccess::capture_history_entry(history(), WHITE, PAWN, B4, BISHOP), 0);
    Board quiet_promotion{"4k3/8/8/8/8/8/p7/4K3 w - - 0 1"};
    quiet_promotion.make(Move(E1, D1));
    cutoff(quiet_promotion, Move(A2, A1, MOVE_PROM, QUEEN));
    load(Board{"7k/8/8/2p1p3/8/3N4/6P1/4K3 w - - 0 1"}, 1);
    const Move capture = ordered_moves().front();
    tt.store(tt.probe(position().tt_key(), ply()), NULL_MOVE, 0, 0, TTBound::UpperBound, 0);
    store_child(capture, -200, 0);
    EXPECT_EQ(SearchTestAccess::quiescence<NodeType::NonPv>(worker, -200, 100), 200);
    EXPECT_EQ(history().capture_score(position(), capture), 0);
}

TEST_F(SearchHistoryTest, QuietCutoffTrainsHistoriesAndExemptsTtAndKillerHints) {
    Board board{board_test::fen::start};
    load(board, 4);
    const Move previous_move = find_move("e2e4");

    with_move(previous_move, [&] {
        const auto moves = ordered_moves();
        ASSERT_GE(moves.size(), 5U);
        const Move tt_move = moves[0];
        const Move killer = moves[1];
        tt.store(tt.probe(position().tt_key(), ply()), tt_move, 0, 4, TTBound::UpperBound);
        history().update_quiet_refutations(OrderingContext{.ply = ply()}, killer);
        store_child(tt_move, 0, 3);
        store_child(killer, 10, 3);
        store_child(moves[2], 25, 3);
        store_child(moves[3], 50, 3);
        store_child(moves[4], -200, 3);
        EXPECT_EQ(search(-200, 100, 4), 200);
        EXPECT_EQ(quiet_history(tt_move), 0);
        EXPECT_EQ(quiet_history(killer), 0);
        EXPECT_EQ(continuation_history(WHITE, PAWN, E4, tt_move), 0);
        EXPECT_EQ(continuation_history(WHITE, PAWN, E4, killer), 0);
        for (Move non_cutoff : {moves[2], moves[3]}) {
            EXPECT_LT(quiet_history(non_cutoff), 0);
            EXPECT_LT(continuation_history(WHITE, PAWN, E4, non_cutoff), 0);
        }
        EXPECT_GT(quiet_history(moves[4]), 0);
        EXPECT_GT(continuation_history(WHITE, PAWN, E4, moves[4]), 0);
        EXPECT_EQ(SearchTestAccess::counter_move_entry(history(), WHITE, PAWN, E4), moves[4]);
        EXPECT_EQ(history().context_for(position(), ply()).primary_killer, moves[4]);
    });
}

TEST_F(SearchHistoryTest, QuietPenaltiesRequireDepthAndTwoRecordedMoves) {
    for (const auto& [depth, non_cutoffs] : {std::pair{3, 2}, std::pair{4, 1}}) {
        SCOPED_TRACE(depth);
        Board board{board_test::fen::start};
        board.make(Move(E2, E4));
        load(board, depth);
        const auto moves = ordered_moves();
        ASSERT_GT(moves.size(), static_cast<std::size_t>(non_cutoffs));
        for (int i = 0; i <= non_cutoffs; ++i)
            store_child(moves[i], i == non_cutoffs ? -200 : 0, depth - 1);
        EXPECT_EQ(search(-200, 100, depth), 200);
        for (int i = 0; i < non_cutoffs; ++i) {
            EXPECT_EQ(quiet_history(moves[i]), 0);
            EXPECT_EQ(continuation_history(WHITE, PAWN, E4, moves[i]), 0);
        }
    }
}

} // namespace search
