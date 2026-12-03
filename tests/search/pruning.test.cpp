#include <algorithm>
#include <array>

#include "eval/evaluation.hpp"
#include "search/parameters.hpp"
#include "support/board_fixtures.hpp"
#include "support/search_fixture.hpp"

namespace search {

using SearchPruningTest = SearchTest;

TEST_F(SearchPruningTest, NullMovePruningReturnsFailSoftCutoff) {
    Board board{board_test::fen::start};
    load(board, 4);
    const PositionKey root_key = position().tt_key();
    tt.store(tt.probe(null_child_key(), 1), NULL_MOVE, -200, 1, TTBound::Exact);

    auto& frames = SearchTestAccess::frames(worker);
    frames[0].state.singular_search_active = true;
    EXPECT_EQ(search(-50, 50, 4), 200);
    EXPECT_TRUE(frames[1].state.singular_search_active);
    EXPECT_TRUE(frames[0].state.singular_search_active);
    EXPECT_FALSE(tt.probe(root_key, 0).record.has_value());

#if LATRUNCULI_SEARCH_STATS
    EXPECT_EQ(counters().null_move_tries[0], 1U);
    EXPECT_EQ(counters().null_move_cutoffs[0], 1U);
#endif
}

TEST_F(SearchPruningTest, PvNodesDoNotUseNullMovePruning) {
    Board baseline_board{board_test::fen::start};
    load(baseline_board, 4);
    PV baseline_pv;
    const Score baseline = pv_search(-50, 50, 4, baseline_pv);

    Board board{board_test::fen::start};
    load(board, 4);
    tt.store(tt.probe(null_child_key(), 1), NULL_MOVE, -200, 1, TTBound::Exact);
    PV pv;
    EXPECT_EQ(pv_search(-50, 50, 4, pv), baseline);

#if LATRUNCULI_SEARCH_STATS
    EXPECT_EQ(counters().null_move_tries[0], 0U);
#endif
}

TEST_F(SearchPruningTest, NullMovePruningRequiresAllGuards) {
    struct Case {
        const char* name;
        const char* fen;
        int depth;
        bool after_null;
    };

    constexpr std::array cases{
        Case{"in check", "k7/8/2K5/8/8/8/R6q/8 b - - 0 1", 4, false},
        Case{"no non-pawn material", board_test::fen::quiet_black_to_move, 4, false},
        Case{"lone rook", "4k3/8/8/8/8/8/8/4K2R w - - 0 1", 4, false},
        Case{"shallow", board_test::fen::start, 2, false},
        Case{"repeated null", board_test::fen::start, 4, true},
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.name);
        Board baseline_board{tc.fen};
        if (tc.after_null)
            load_after_null(baseline_board, tc.depth);
        else
            load(baseline_board, tc.depth);
        const Score baseline = search(-50, 50, tc.depth);

        Board board{tc.fen};
        if (tc.after_null)
            load_after_null(board, tc.depth);
        else
            load(board, tc.depth);
        tt.store(tt.probe(null_child_key(), ply() + 1),
                 NULL_MOVE,
                 -200,
                 std::max(0, tc.depth - 3),
                 TTBound::Exact);
        EXPECT_EQ(search(-50, 50, tc.depth), baseline);

#if LATRUNCULI_SEARCH_STATS
        EXPECT_EQ(counters().null_move_tries[ply()], 0U);
#endif
    }
}

TEST_F(SearchPruningTest, NullMovePruningHonorsParentUpperBoundVeto) {
    Board board{board_test::fen::start};
    load(board, 4);
    tt.store(tt.probe(position().tt_key(), ply()), NULL_MOVE, 49, 4, TTBound::UpperBound);
    tt.store(tt.probe(null_child_key(), 1), NULL_MOVE, -200, 1, TTBound::Exact);
    EXPECT_NE(search(-50, 50, 4), 200);
    const auto stored = record();
    ASSERT_TRUE(stored);
    EXPECT_FALSE(stored->move.is_null());

#if LATRUNCULI_SEARCH_STATS
    EXPECT_EQ(counters().null_move_tries[0], 0U);
#endif
}

TEST_F(SearchPruningTest, NullMoveReenablesAfterARealDescendantMove) {
    load_after_null(Board{board_test::fen::start}, 5);
    const Move real_move = find_move("e7e5");
    ASSERT_FALSE(real_move.is_null());
    const PositionKey immediate = null_child_key();
    const PositionKey descendant = descendant_null_key(real_move);

    tt.store(tt.probe(position().tt_key(), ply()), real_move, 0, 0, TTBound::LowerBound);
    (void)search(-50, 50, 5);

    EXPECT_FALSE(tt.probe(immediate, 0).record.has_value());
    EXPECT_TRUE(tt.probe(descendant, 0).record.has_value());
}

TEST_F(SearchPruningTest, NullMoveContextRequiresAnActualNullSearchEdge) {
    load(Board{board_test::fen::start}, 1);
    ply() = 1;
    ASSERT_FALSE(position().can_unmake());
    const Score static_eval = eval::evaluate(position());
    const Score beta = static_eval - default_parameters.futility_margin[1];

    // A loaded position at a nonzero ply still permits reverse futility.
    EXPECT_EQ(search(beta - 1, beta, 1), static_eval);
    EXPECT_EQ(worker.node_count(), 1U);
    EXPECT_FALSE(record());
}

TEST_F(SearchPruningTest, AfterNullMoveSkipsReverseFutilityButRetainsOrdinaryTtStores) {
    load_after_null(Board{board_test::fen::start}, 1);
    const Score static_eval = eval::evaluate(position());
    const Score beta = static_eval - default_parameters.futility_margin[1];
    const Score expected = static_eval + 200;
    const Move first = ordered_moves().front();
    store_child(first, -expected, 0);
    EXPECT_EQ(search(beta - 1, beta, 1), expected);
    const auto stored = record();
    ASSERT_TRUE(stored);
    EXPECT_EQ(stored->bound, TTBound::LowerBound);
    EXPECT_EQ(stored->depth, 1);
    EXPECT_EQ(stored->score, expected);
}

TEST_F(SearchPruningTest, AfterNullMoveStillAllowsMoveLoopFutility) {
    load_after_null(Board{board_test::fen::start}, 2);
    const Score alpha = eval::evaluate(position()) + default_parameters.futility_margin[2] + 1;
    const auto moves = ordered_moves();
    ASSERT_GT(moves.size(), 1U);
    (void)search(alpha, alpha + 100, 2);
    const auto stored = record();
    ASSERT_TRUE(stored);
    EXPECT_EQ(stored->depth, 2);
    EXPECT_GE(worker.node_count(), 2U);
    with_move(moves[1], [&] { EXPECT_FALSE(record()); });
#if LATRUNCULI_SEARCH_STATS
    EXPECT_EQ(counters().futility_skips[ply()], 1U);
#endif
}

TEST_F(SearchPruningTest, RazoringPreservesPvAndContinuesUnlessFailLow) {
    Board board{board_test::fen::quiet_black_to_move};
    load(board, 2);
    const Score static_eval = eval::evaluate(position());
    PV saved_pv;
    saved_pv.update(Move{A8, B8}, PV{});
    SearchTestAccess::frames(worker)[0].pv = saved_pv;
    EXPECT_EQ(search(static_eval + default_parameters.razor_margin[2] + 1,
                     static_eval + default_parameters.razor_margin[2] + 101,
                     2),
              static_eval);
    EXPECT_EQ(SearchTestAccess::frames(worker)[0].pv, saved_pv);
    const auto stored = record();
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->depth, 0);

#if LATRUNCULI_SEARCH_STATS
    EXPECT_EQ(counters().razor_cutoffs[0], 1U);
#endif

    // The queen capture raises the razor result above alpha, so main search continues.
    load(Board{"4k3/8/8/8/2q5/3P4/8/4K3 w - - 0 1"}, 1);
    const Score alpha = eval::evaluate(position()) + default_parameters.razor_margin[1];
    auto& frame = SearchTestAccess::frames(worker)[0];
    frame.pv = saved_pv;
    SearchTestAccess::frames(worker)[1].pv.update(Move{E7, E5}, PV{});
    EXPECT_GE(search(alpha, alpha + 1, 1), alpha + 1);
    EXPECT_EQ(frame.state.static_eval, eval::evaluate(position()));
    EXPECT_EQ(frame.pv, saved_pv);
    ASSERT_TRUE(record());
    EXPECT_EQ(record()->depth, 1);
#if LATRUNCULI_SEARCH_STATS
    EXPECT_EQ(counters().razor_tries[0], 1U);
    EXPECT_EQ(counters().razor_cutoffs[0], 0U);
#endif
}

TEST_F(SearchPruningTest, RazoringRequiresAllGuards) {
    struct Case {
        const char* name;
        const char* fen;
        int depth;
        bool after_null;
        bool pv;
        bool seed_tt;
        int alpha_offset;
    };

    constexpr auto& margins = default_parameters.razor_margin;
    constexpr std::array cases{
        Case{"PV", board_test::fen::quiet_black_to_move, 2, false, true, false, margins[2] + 1},
        Case{"check", "k7/8/2K5/8/8/8/R6q/8 b - - 0 1", 2, false, false, false, margins[2] + 1},
        Case{"deep",
             board_test::fen::quiet_black_to_move,
             4,
             false,
             false,
             false,
             margins[3] + 101},
        Case{"after null", board_test::fen::start, 2, true, false, false, margins[2] + 1},
        Case{"TT move", board_test::fen::start, 2, false, false, true, margins[2] + 1},
        Case{"inside margin", board_test::fen::start, 2, false, false, false, margins[2] - 1},
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.name);
        Board board{tc.fen};
        if (tc.after_null)
            load_after_null(board, tc.depth);
        else
            load(board, tc.depth);
        if (tc.seed_tt) {
            const Move move = ordered_moves().front();
            tt.store(tt.probe(position().tt_key(), ply()), move, 0, 0, TTBound::Exact);
        }
        const Score alpha = eval::evaluate(position()) + tc.alpha_offset;
        if (tc.pv) {
            PV pv;
            (void)pv_search(alpha, alpha + 100, tc.depth, pv);
        } else {
            (void)search(alpha, alpha + 100, tc.depth);
        }
        ASSERT_TRUE(record().has_value());
        EXPECT_EQ(record()->depth, tc.depth);
    }
}

TEST_F(SearchPruningTest, ReverseFutilityPruningReturnsStaticEval) {
    Board board{board_test::fen::start};
    load(board, 1);
    const Score static_eval = eval::evaluate(position());
    const Score beta = static_eval - default_parameters.futility_margin[1];

    EXPECT_EQ(search(beta - 1, beta, 1), static_eval);
    EXPECT_FALSE(record().has_value());
}

TEST_F(SearchPruningTest, FutilitySkipsOnlyAfterFirstLegalQuiet) {
    Board expected_board{board_test::fen::start};
    load(expected_board, 2);
    const Score alpha = eval::evaluate(position()) + default_parameters.futility_margin[2] + 1;
    const Score beta = alpha + 100;
    const Move first = ordered_moves().front();
    const Score expected = with_move(first, [&] { return -search(-beta, -alpha, 1); });

    Board board{board_test::fen::start};
    load(board, 2);
    EXPECT_EQ(search(alpha, beta, 2), expected);

#if LATRUNCULI_SEARCH_STATS
    EXPECT_EQ(counters().futility_skips[0], 1U);
#endif
}

TEST_F(SearchPruningTest, FutilityRequiresAllGuards) {
    Board eval_board{board_test::fen::start};
    const Score static_eval = eval::evaluate(eval_board);
    struct Case {
        const char* name;
        const char* fen;
        int depth;
        Score alpha;
        bool pv;
    };
    const Score threshold = static_eval + default_parameters.futility_margin[2];
    const std::array cases{
        Case{"PV", board_test::fen::start, 2, threshold + 1, true},
        Case{"check", "k7/8/2K5/8/8/8/R6q/8 b - - 0 1", 2, 1000, false},
        Case{"deep", board_test::fen::start, 4, threshold + 1, false},
        Case{"mate alpha", board_test::fen::start, 2, scores::mate_bound, false},
        Case{"inside margin", board_test::fen::start, 2, threshold - 1, false},
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.name);
        Board board{tc.fen};
        load(board, tc.depth);
        if (tc.alpha >= scores::mate_bound) {
            // Bypass razoring so this case reaches the move-loop futility guard.
            tt.store(tt.probe(position().tt_key(), ply()),
                     ordered_moves().front(),
                     0,
                     0,
                     TTBound::UpperBound);
        }
        if (tc.pv) {
            PV pv;
            (void)pv_search(tc.alpha, tc.alpha + 100, tc.depth, pv);
        } else {
            (void)search(tc.alpha, tc.alpha + 100, tc.depth);
        }
#if LATRUNCULI_SEARCH_STATS
        EXPECT_EQ(counters().futility_skips[0], 0U);
#endif
    }
}

TEST_F(SearchPruningTest, FutilityKeepsTacticalMoves) {
    struct Case {
        const char* fen;
        Move first;
        Move tactical;
        bool killer;
    };
    constexpr std::array cases{
        Case{"4k3/8/8/8/8/8/R6r/4K3 w - - 0 1", Move(E1, D1), Move(A2, H2), false},
        Case{"4k3/P6p/8/8/8/8/8/4K3 w - - 0 1",
             Move(E1, D1),
             Move(A7, A8, MOVE_PROM, QUEEN),
             false},
        Case{"4k3/8/8/8/8/8/R7/4K3 w - - 0 1", Move(A2, A3), Move(A2, E2), true},
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.fen);
        Board board{tc.fen};
        load(board, 2);
        const Score alpha = eval::evaluate(position()) + default_parameters.futility_margin[2] + 1;
        const Score beta = alpha + 1000;
        tt.store(tt.probe(position().tt_key(), ply()), tc.first, 0, 0, TTBound::Exact);
        if (tc.killer)
            history().update_quiet_refutations(OrderingContext{.ply = ply()}, tc.tactical);
        store_child(tc.tactical, -(beta + 100), 1);
        EXPECT_GE(search(alpha, beta, 2), beta);
    }
}

TEST_F(SearchPruningTest, FutilityKeepsLaterCheckingQuietHintsAndGeneratedMoves) {
    for (const bool checking_is_hint : {true, false}) {
        SCOPED_TRACE(checking_is_hint ? "quiet hint" : "generated quiet");
        Board board{"4k3/8/8/8/8/8/R7/4K3 w - - 0 1"};
        load(board, 2);

        const Move first{A2, A3};
        const Move skipped{E1, D1};
        const Move checking{A2, E2};
        ASSERT_TRUE(position().is_legal_move(first));
        ASSERT_TRUE(position().is_legal_move(skipped));
        ASSERT_TRUE(position().is_legal_move(checking));
        EXPECT_FALSE(position().gives_check(skipped));
        EXPECT_TRUE(position().gives_check(checking));

        if (checking_is_hint)
            history().update_quiet_refutations(OrderingContext{.ply = ply()}, checking);
        history().update_quiet_refutations(OrderingContext{.ply = ply()}, skipped);

        const auto moves = ordered_moves(first);
        const auto skipped_it = std::find(moves.begin(), moves.end(), skipped);
        const auto checking_it = std::find(moves.begin(), moves.end(), checking);
        ASSERT_FALSE(moves.empty());
        ASSERT_EQ(moves.front(), first);
        ASSERT_NE(skipped_it, moves.end());
        ASSERT_NE(checking_it, moves.end());
        ASSERT_LT(skipped_it, checking_it);

        const Score alpha = eval::evaluate(position()) + default_parameters.futility_margin[2] + 1;
        const Score beta = alpha + 1000;
        tt.store(tt.probe(position().tt_key(), ply()), first, 0, 0, TTBound::Exact);
        store_child(checking, -(beta + 100), 1);
        EXPECT_GE(search(alpha, beta, 2), beta);

#if LATRUNCULI_SEARCH_STATS
        EXPECT_EQ(counters().futility_skips[0], 1U);
#endif
    }
}

TEST_F(SearchPruningTest, LateMovePruningRequiresNonPvAndNegativeCombinedHistory) {
    const auto run_case = [&](bool negative_history, bool pv_node) {
        Board board{board_test::fen::start};
        load(board, 2);
        const Move previous = find_move("e2e4");
        Score result = -scores::inf;

        with_move(previous, [&] {
            auto moves = ordered_moves();
            ASSERT_GT(moves.size(), 12U);
            const Move late_quiet = moves.back();
            ASSERT_EQ(late_quiet.type(), BASIC_MOVE);
            ASSERT_FALSE(position().is_capture(late_quiet));
            ASSERT_FALSE(position().gives_check(late_quiet));

            if (negative_history) {
                SearchTestAccess::quiet_history_entry(
                    history(),
                    position().side_to_move(),
                    late_quiet.from(),
                    late_quiet.to()) = 4;
                SearchTestAccess::continuation_history_entry(
                    history(),
                    WHITE,
                    PAWN,
                    E4,
                    position().piece_type_on(late_quiet.from()),
                    late_quiet.to()) = -9;
            }

            moves = ordered_moves();
            const auto late_it = std::find(moves.begin(), moves.end(), late_quiet);
            ASSERT_NE(late_it, moves.end());
            ASSERT_GT(late_it - moves.begin(), 12);
            EXPECT_EQ(history().quiet_score(history().context_for(position(), ply()),
                                            position(),
                                            late_quiet)
                          < 0,
                      negative_history);

            for (Move move : moves)
                store_child(move, move == late_quiet ? -200 : 0, 1);

            if (pv_node) {
                PV pv;
                result = pv_search(-200, 100, 2, pv);
                // Searching the late child replaces its seeded null TT move.
                with_move(late_quiet, [&] {
                    const auto searched = record();
                    ASSERT_TRUE(searched.has_value());
                    EXPECT_FALSE(searched->move.is_null());
                });
            } else {
                result = search(-200, 100, 2);
            }
        });

        return result;
    };

    EXPECT_EQ(run_case(false, false), 200);
    EXPECT_EQ(run_case(true, false), 0);
    run_case(true, true);
}

} // namespace search
