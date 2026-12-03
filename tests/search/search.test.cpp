#include <algorithm>
#include <array>

#include "eval/evaluation.hpp"
#include "search/parameters.hpp"
#include "support/board_fixtures.hpp"
#include "support/search_fixture.hpp"

namespace search {

TEST_F(SearchTest, HandlesDrawAndMaxPlyExits) {
    Board drawn{board_test::fen::kings_only};
    load(drawn);
    EXPECT_EQ(search(-scores::inf, scores::inf, 2), scores::draw);

    Board max_ply{board_test::fen::quiet_black_to_move};
    load(max_ply);
    ply() = engine::max_search_ply;
    auto& terminal = SearchTestAccess::frames(worker)[ply()];
    terminal.pv.update(Move{E2, E4}, PV{});
    const PV saved_pv = terminal.pv;
    EXPECT_EQ(search(-scores::inf, scores::inf, 1), eval::evaluate(position()));
    EXPECT_EQ(terminal.pv, saved_pv);
    SearchTestAccess::set_nodes(worker, 0);
    PV pv;
    EXPECT_EQ(pv_search(-scores::inf, scores::inf, 1, pv), eval::evaluate(position()));
    EXPECT_TRUE(terminal.pv.empty());
    EXPECT_TRUE(pv.empty());
    EXPECT_FALSE(record());

    Board drawn_max{"k7/8/8/8/8/8/4r3/K2Q4 w - - 100 1"};
    load(drawn_max);
    ply() = engine::max_search_ply;
    EXPECT_EQ(search(-scores::inf, scores::inf, 1), scores::draw);
}

TEST_F(SearchTest, AdjudicatesFiftyMoveBoundaryBeforeTtAndMaxPly) {
    struct Case {
        const char* fen;
        int search_ply;
        Score value;
    };
    constexpr std::array cases{
        Case{"7k/6Q1/5K2/8/8/8/8/8 b - - 100 1", 3, -scores::mate + 3},
        Case{"7k/6Q1/5K2/8/8/8/8/8 b - - 100 1",
             engine::max_search_ply,
             -scores::mate + engine::max_search_ply},
        Case{"7k/7Q/5K2/8/8/8/8/8 b - - 100 1", 3, scores::draw},
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.fen);
        SCOPED_TRACE(tc.search_ply);
        Board board{tc.fen};
        load(board);
        ply() = tc.search_ply;
        tt.store(tt.probe(position().tt_key(), ply()), NULL_MOVE, 1234, 8, TTBound::Exact);
        EXPECT_EQ(search(-1, 0, 2), tc.value);
        PV pv;
        EXPECT_EQ(pv_search(-scores::inf, scores::inf, 2, pv), tc.value);
    }
}

TEST_F(SearchTest, ReturnsFailSoftValues) {
    constexpr auto one_evasion = board_test::fen::one_legal_evasion;
    constexpr int depth = 1;
    const Move evasion{A8, B8};

    struct Case {
        const char* name;
        Score alpha;
        Score beta;
    };

    constexpr std::array cases{
        Case{"fail low", -100, 0},
        Case{"fail high", -1000, -900},
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.name);
        Board child_board{one_evasion};
        load(child_board, depth);
        ASSERT_TRUE(position().is_legal_move(evasion));
        const Score expected =
            -with_move(evasion, [&] { return search(-tc.beta, -tc.alpha, depth - 1); });

        Board board{one_evasion};
        load(board, depth);
        const Score actual = search(tc.alpha, tc.beta, depth);
        EXPECT_EQ(actual, expected);
        EXPECT_NE(actual, tc.name == std::string_view{"fail low"} ? tc.alpha : tc.beta);
    }
}

TEST_F(SearchTest, CompletedMoveLoopDetectsStalemate) {
    Board board{board_test::fen::stalemate};
    load(board);
    EXPECT_EQ(search(-scores::inf, scores::inf, 1), scores::draw);
    const auto stored = record();
    ASSERT_TRUE(stored);
    EXPECT_EQ(stored->depth, 1);
    EXPECT_EQ(stored->score, scores::draw);
    EXPECT_EQ(stored->bound, TTBound::Exact);
    load(board);
    PV pv;
    EXPECT_EQ(pv_search(-scores::inf, scores::inf, 1, pv), scores::draw);
    EXPECT_TRUE(pv.empty());
}

TEST_F(SearchTest, AppliesMateDistanceBounds) {
    Board board{board_test::fen::quiet_black_to_move};
    load(board);
    ply() = 4;

    constexpr Score lower = -scores::mate + 4;
    EXPECT_EQ(search(-scores::inf, lower - 1, 1), lower);

    load(board);
    ply() = 4;
    constexpr Score upper = scores::mate - 5;
    EXPECT_EQ(search(upper + 1, scores::inf, 1), upper + 1);
}

TEST_F(SearchTest, UsesOnlyDepthEligibleTtBounds) {
    struct Case {
        const char* name;
        TTBound bound;
        Score score;
        Score alpha;
        Score beta;
    };

    constexpr std::array cases{
        Case{"exact", TTBound::Exact, 321, -scores::inf, scores::inf},
        Case{"lower", TTBound::LowerBound, 500, 100, 200},
        Case{"upper", TTBound::UpperBound, -500, -200, -100},
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.name);
        Board board{board_test::fen::quiet_black_to_move};
        load(board, 2);
        tt.store(tt.probe(position().tt_key(), ply()), NULL_MOVE, tc.score, 2, tc.bound);
        EXPECT_EQ(search(tc.alpha, tc.beta, 2), tc.score);

#if LATRUNCULI_SEARCH_STATS
        EXPECT_EQ(counters().main_tt_cutoffs[0], 1U);
        EXPECT_EQ(counters().q_tt_probes[0], 0U);
#endif
    }

    Board baseline_board{board_test::fen::quiet_black_to_move};
    load(baseline_board, 2);
    const Score baseline = search(-scores::inf, scores::inf, 2);

    Board shallow_board{board_test::fen::quiet_black_to_move};
    load(shallow_board, 2);
    tt.store(tt.probe(position().tt_key(), ply()), Move(H1, H2), baseline + 500, 1, TTBound::Exact);
    EXPECT_EQ(search(-scores::inf, scores::inf, 2), baseline);
}

TEST_F(SearchTest, StoresWindowClassifiedTtBounds) {
    Board exact_board{board_test::fen::quiet_black_to_move};
    load(exact_board, 2);
    const Score exact = search(-scores::inf, scores::inf, 2);
    auto stored = record();
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->score, exact);
    EXPECT_EQ(stored->depth, 2);
    EXPECT_EQ(stored->bound, TTBound::Exact);

    Board lower_source{board_test::fen::one_legal_evasion};
    load(lower_source, 1);
    const Score full = search(-scores::inf, scores::inf, 1);

    Board lower_board{board_test::fen::one_legal_evasion};
    load(lower_board, 1);
    EXPECT_GE(search(full - 150, full - 50, 1), full - 50);
    stored = record();
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->bound, TTBound::LowerBound);

    Board upper_board{board_test::fen::one_legal_evasion};
    load(upper_board, 1);
    EXPECT_LT(search(-100, 0, 1), -100);
    stored = record();
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->bound, TTBound::UpperBound);

    Board mate{"7k/6Q1/6K1/8/8/8/8/8 b - - 0 1"};
    load(mate, 2);
    ply() = 3;
    EXPECT_EQ(search(-scores::inf, scores::inf, 2), -scores::mate + 3);
    stored = record();
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->score, -scores::mate + ply());
    EXPECT_EQ(stored->bound, TTBound::Exact);
    EXPECT_EQ(stored->move, NULL_MOVE);
}

TEST_F(SearchTest, SingularExclusionDoesNotCreateMateOrStalemate) {
    for (const char* fen : {"k7/8/1PK5/8/8/8/P7/8 b - - 0 1", board_test::fen::one_legal_evasion}) {
        SCOPED_TRACE(fen);
        load(Board{fen});
        ply() = 1;
        const Move only = find_move("a8b8");
        ASSERT_FALSE(only.is_null());
        tt.store(tt.probe(position().tt_key(), ply()), only, 1000, 9, TTBound::Exact);
        SearchTestAccess::frames(worker)[ply()].state.excluded_move = only;
        SearchTestAccess::frames(worker)[ply()].state.singular_search_active = true;

        EXPECT_EQ(search(200, 201, 3), 200);
        EXPECT_EQ(position().to_fen(), fen);
        const auto stored = record();
        ASSERT_TRUE(stored);
        EXPECT_EQ(stored->score, 1000);
        EXPECT_EQ(stored->depth, 9);
        EXPECT_EQ(stored->bound, TTBound::Exact);
        EXPECT_EQ(stored->move, only);
    }
}

TEST_F(SearchTest, SingularExtensionRequiresFailLow) {
    // At depth eight, a TT score of 1000 gives a singular beta of 984.
    for (Score alternative_score : {983, 984}) {
        SCOPED_TRACE(alternative_score);
        load(Board{board_test::fen::quiet_black_to_move}, 12);
        ply() = 1;
        SearchTestAccess::root_iteration_depth(worker) = 12;
        const Move tt_move = find_move("a8b8");
        store_child(find_move("a8a7"), -alternative_score, engine::max_search_depth);
        tt.store(tt.probe(position().tt_key(), ply()), tt_move, 1000, 5, TTBound::LowerBound);

        search(999, 1000, 8);
        EXPECT_EQ(position().to_fen(), board_test::fen::quiet_black_to_move);
        EXPECT_TRUE(SearchTestAccess::frames(worker)[ply()].state.excluded_move.is_null());
        EXPECT_FALSE(SearchTestAccess::frames(worker)[ply()].state.singular_search_active);
        const auto child = with_move(tt_move, [&] { return record(); });
        ASSERT_TRUE(child);
        EXPECT_EQ(child->depth, alternative_score < 984 ? 8 : 7);
    }
}

TEST_F(SearchTest, SingularExtensionBuildsLegalPv) {
    load(Board{board_test::fen::one_legal_evasion}, 12);
    ply() = 1;
    SearchTestAccess::root_iteration_depth(worker) = 12;
    const Move only = find_move("a8b8");
    tt.store(tt.probe(position().tt_key(), ply()), only, 30000, 7, TTBound::LowerBound);

    PV pv;
    pv_search(-scores::inf, scores::inf, 8, pv);
    ASSERT_FALSE(pv.empty());
    EXPECT_EQ(pv.front(), only);
    const auto child = with_move(only, [&] { return record(); });
    ASSERT_TRUE(child);
    EXPECT_GE(child->depth, 8);

    Board replay{position()};
    for (int index = 0; index < pv.size(); ++index) {
        const Move move = pv.move_at(index);
        ASSERT_TRUE(replay.is_legal_move(move));
        replay.make(move);
    }
}

TEST_F(SearchTest, SingularMulticutLeavesTtAndHistoryUnchanged) {
    load(Board{board_test::fen::quiet_black_to_move}, 12);
    ply() = 1;
    SearchTestAccess::root_iteration_depth(worker) = 12;
    const Move tt_move = find_move("a8b8");
    const Move alternative = find_move("a8a7");
    store_child(alternative, -1134, engine::max_search_depth);
    tt.store(tt.probe(position().tt_key(), ply()), tt_move, 1000, 5, TTBound::LowerBound);

    // Return singular beta (1000 - 16), not the alternative's fail-soft score of 1134.
    EXPECT_EQ(search(983, 984, 8), 984);
    EXPECT_EQ(position().to_fen(), board_test::fen::quiet_black_to_move);
    const auto stored = record();
    ASSERT_TRUE(stored);
    EXPECT_EQ(stored->depth, 5);
    EXPECT_EQ(stored->score, 1000);
    EXPECT_EQ(stored->bound, TTBound::LowerBound);
    EXPECT_EQ(stored->move, tt_move);
    for (Move move : {tt_move, alternative}) {
        EXPECT_EQ(quiet_history(move), 0);
        EXPECT_FALSE(history().is_killer(move, ply()));
    }
    auto& frame = SearchTestAccess::frames(worker)[ply()];
    EXPECT_EQ(frame.state.static_eval, eval::evaluate(position()));
    EXPECT_TRUE(frame.state.excluded_move.is_null());
    EXPECT_FALSE(frame.state.singular_search_active);

    // Inside a verification subtree, this same result must not take a multicut.
    frame.state.singular_search_active = true;
    (void)search(983, 984, 8);
    ASSERT_TRUE(record());
    EXPECT_EQ(record()->depth, 8);
    EXPECT_TRUE(frame.state.singular_search_active);
    EXPECT_TRUE(frame.state.excluded_move.is_null());
    const auto& child = SearchTestAccess::frames(worker)[ply() + 1];
    EXPECT_TRUE(child.state.singular_search_active);
    EXPECT_TRUE(child.state.excluded_move.is_null());

    // A later ordinary call reuses that child frame without the inherited restriction.
    frame.state.singular_search_active = false;
    PV pv;
    (void)pv_search(-scores::inf, scores::inf, 1, pv);
    EXPECT_FALSE(child.state.singular_search_active);
    EXPECT_FALSE(frame.state.singular_search_active);
}

TEST_F(SearchTest, InterruptedSingularSearchRestoresState) {
    for (bool was_active : {false, true}) {
        SCOPED_TRACE(was_active);
        limits.nodes = 4096;
        load(Board{board_test::fen::quiet_black_to_move}, 12);
        ply() = 1;
        SearchTestAccess::root_iteration_depth(worker) = 12;
        tt.store(tt.probe(position().tt_key(), ply()),
                 find_move("a8b8"),
                 1000,
                 5,
                 TTBound::LowerBound);
        SearchTestAccess::frames(worker)[ply()].state.singular_search_active = was_active;
        auto& frame = SearchTestAccess::frames(worker)[ply()];
        frame.state.static_eval = 456;
        frame.state.real_move = true;

        // The parent and excluded root run; the next child polls the node limit.
        SearchTestAccess::set_nodes(worker, 4094);
        PV pv;
        EXPECT_EQ(pv_search(-1000, 1000, 8, pv), -1000);
        EXPECT_EQ(worker.node_count(), 4096U);
        EXPECT_EQ(position().to_fen(), board_test::fen::quiet_black_to_move);
        EXPECT_FALSE(frame.state.static_eval);
        EXPECT_FALSE(frame.state.real_move);
        EXPECT_TRUE(frame.state.excluded_move.is_null());
        EXPECT_EQ(SearchTestAccess::frames(worker)[ply()].state.singular_search_active, was_active);
        EXPECT_TRUE(pv.empty());
        EXPECT_TRUE(frame.pv.empty());
        const auto stored = record();
        ASSERT_TRUE(stored);
        EXPECT_EQ(stored->depth, 5);
    }
}

TEST_F(SearchTest, PvSearchMatchesFullWindowAndBuildsPv) {
    constexpr std::array positions{board_test::fen::start, board_test::fen::perft_position_6};
    for (const char* fen : positions) {
        SCOPED_TRACE(fen);
        Board baseline_board{fen};
        load(baseline_board, 3);
        const Score baseline = search(-scores::inf, scores::inf, 3);

        Board board{fen};
        load(board, 3);
        PV pv;
        EXPECT_EQ(pv_search(-scores::inf, scores::inf, 3, pv), baseline);
        ASSERT_FALSE(pv.empty());
        EXPECT_TRUE(position().is_legal_move(pv.front()));
    }
}

TEST_F(SearchTest, PvSearchRebuildsContinuationWithRetainedTt) {
    // This proven mate is independent of learned ordering and selective pruning.
    Board board{"7k/8/5K2/8/8/8/8/Q7 b - - 0 1"};
    load(board, 4);

    PV cold_pv;
    const Score value = pv_search(-scores::inf, scores::inf, 4, cold_pv);
    ASSERT_GE(cold_pv.size(), 4);
    ASSERT_EQ(value, -scores::mate + 4);

    const auto stored = record();
    ASSERT_TRUE(stored.has_value());
    ASSERT_EQ(stored->bound, TTBound::Exact);
    ASSERT_GE(stored->depth, 4);

    PV warm_pv;
    EXPECT_EQ(pv_search(-scores::inf, scores::inf, 4, warm_pv), value);
    ASSERT_GE(warm_pv.size(), 4);

    Board replay{board};
    for (int index = 0; index < warm_pv.size(); ++index) {
        SCOPED_TRACE(index);
        const Move move = warm_pv.move_at(index);
        ASSERT_TRUE(replay.is_legal_move(move));
        replay.make(move);
    }
    ASSERT_TRUE(replay.is_check());
    ASSERT_TRUE(movegen::UnscoredMoves(replay).next().is_null());
}

TEST_F(SearchTest, PvNodeIgnoresLowerTtBound) {
    const Board board{board_test::fen::quiet_black_to_move};
    load(board, 2);
    PV baseline_pv;
    const Score baseline = pv_search(-scores::inf, scores::inf, 2, baseline_pv);
    const Score alpha = baseline - 100;
    const Score beta = baseline + 100;
    const Score bogus = beta + 25;

    load(board, 2);
    tt.store(tt.probe(position().tt_key(), ply()), NULL_MOVE, bogus, 2, TTBound::LowerBound);
    PV pv;
    EXPECT_EQ(pv_search(alpha, beta, 2, pv), baseline);
}

TEST_F(SearchTest, CaptureHistoryAdjustsLateMoveReductions) {
    const Board board{board_test::fen::perft_position_2};
    for (int capture_history : {-8192, 8192}) {
        SCOPED_TRACE(capture_history);
        load(board, 6);
        for (Move move : ordered_moves()) {
            // Satisfy both reduced and full-depth child searches without changing history.
            store_child(move, 100, 5);
            if (position().is_capture(move)) {
                SearchTestAccess::capture_history_entry(
                    history(),
                    position().side_to_move(),
                    position().piece_type_on(move.from()),
                    move.to(),
                    position().captured_piece_type(move)) = capture_history;
            }
        }
        tt.store(tt.probe(null_child_key(), 1), NULL_MOVE, 100, 5, TTBound::Exact);
        EXPECT_EQ(search(-50, 50, 6), -100);
        EXPECT_EQ(position().to_fen(), board.to_fen());
#if LATRUNCULI_SEARCH_STATS
        EXPECT_GT(counters().capture_nonzero, 0U);
        if (capture_history < 0)
            EXPECT_GT(counters().capture_increased, 0U);
        else
            EXPECT_GT(counters().capture_decreased, 0U);
#endif
    }
}

TEST_F(SearchTest, StaticEvalPathInvalidatesSkippedEvaluations) {
    Board board{board_test::fen::start};
    load(board, 2);
    auto& frames = SearchTestAccess::frames(worker);
    with_move(Move(E2, E4), [&] {
        const Score expected = eval::evaluate(position());
        (void)search(-scores::inf, scores::inf, 1);
        EXPECT_EQ(frames[ply()].state.static_eval, expected);
        EXPECT_TRUE(frames[ply()].state.real_move);

        // A PV re-search at the same ply must not retain the previous non-PV value.
        tt.clear();
        PV pv;
        (void)pv_search(-scores::inf, scores::inf, 1, pv);
        EXPECT_FALSE(frames[ply()].state.static_eval.has_value());

        frames[ply()].state.static_eval = expected;
        tt.store(tt.probe(position().tt_key(), ply()), NULL_MOVE, 100, 2, TTBound::Exact);
        EXPECT_EQ(search(-1, 0, 2), 100);
        EXPECT_FALSE(frames[ply()].state.static_eval.has_value());

        frames[ply()].state.static_eval = expected;
        tt.clear();
        (void)search(-scores::inf, scores::inf, 0);
        EXPECT_FALSE(frames[ply()].state.static_eval.has_value());
    });

    with_null_move([&] {
        (void)search(-scores::inf, scores::inf, 1);
        EXPECT_FALSE(frames[ply()].state.real_move);
    });

    Board checked{"4k3/8/8/8/8/8/4Q3/4K3 b - - 0 1"};
    load(checked, 1);
    frames[0].state.static_eval = 100;
    (void)search(-scores::inf, scores::inf, 1);
    EXPECT_FALSE(frames[0].state.static_eval.has_value());
}

TEST_F(SearchTest, LmrResearchesAtFullDepthAfterAlphaImprovement) {
    Board baseline_board{board_test::fen::start};
    load(baseline_board, 4);
    const Score expected = search(-2000, 2000, 4);

    Board board{board_test::fen::start};
    load(board, 4);
    const auto moves = ordered_moves();
    ASSERT_GE(moves.size(), 4U);
    store_child(moves[3], -1500, 2);
    EXPECT_EQ(search(-2000, 2000, 4), expected);

#if LATRUNCULI_SEARCH_STATS
    EXPECT_GT(counters().lmr_tries[0], 0U);
    EXPECT_GT(counters().lmr_researches[0], 0U);
#endif
}

TEST_F(SearchTest, DecliningLmrStillVerifiesAnApparentReducedCutoff) {
    Board board{board_test::fen::start};
    board.make(Move(E2, E4));
    board.make(Move(E7, E5));
    const auto prepare = [&] {
        load(board, 5);
        ply() = 2;
        SearchTestAccess::frames(worker)[0].state.static_eval = eval::evaluate(position()) + 100;
        SearchTestAccess::frames(worker)[1].state.real_move = true;
    };
    prepare();
    const Score expected = search(-2000, 2000, 5);
    ASSERT_LT(expected, 2000);
    prepare();
    const auto moves = ordered_moves();
    ASSERT_GE(moves.size(), 4U);
    ASSERT_FALSE(position().is_capture(moves[3]));
    ASSERT_FALSE(position().gives_check(moves[3]));
    // Depth one can satisfy the extra-reduced search, but not its depth-four verification.
    store_child(moves[3], -2500, 1);
    // The extra search can change later selective-search decisions. Check that the false
    // cutoff was rejected and the seeded child was verified at full depth, not score equality.
    EXPECT_LT(search(-2000, 2000, 5), 2000);
    with_move(moves[3], [&] {
        const auto verified = record();
        ASSERT_TRUE(verified.has_value());
        EXPECT_GE(verified->depth, 4);
        EXPECT_NE(verified->score, -2500);
    });
}

TEST_F(SearchTest, LmrSkipsTacticalAndEvasionMoves) {
    struct Case {
        const char* fen;
        Move tt_move;
        Move killer;
        Move candidate;
    };
    constexpr std::array cases{
        Case{board_test::fen::white_pawn_on_a7,
             Move(E1, D1),
             NULL_MOVE,
             Move(A7, A8, MOVE_PROM, ROOK)},
        Case{board_test::fen::checking_move_candidates, Move(A1, A8), Move(B1, G6), Move(D1, A4)},
        Case{"4k3/8/8/8/8/8/4Q3/4K3 b - - 0 1", NULL_MOVE, NULL_MOVE, NULL_MOVE},
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.fen);
        Board board{tc.fen};
        load(board, 4);
        auto moves = ordered_moves(tc.tt_move);
        Move candidate = tc.candidate;
        if (candidate.is_null()) {
            ASSERT_GE(moves.size(), 3U);
            candidate = moves[2];
        } else {
            tt.store(tt.probe(position().tt_key(), ply()), tc.tt_move, 0, 0, TTBound::Exact);
            if (!tc.killer.is_null())
                history().update_quiet_refutations(OrderingContext{.ply = ply()}, tc.killer);
            SearchTestAccess::quiet_history_entry(
                history(),
                position().side_to_move(),
                candidate.from(),
                candidate.to()) = 16;
            moves = ordered_moves(tc.tt_move);
        }
        const auto it = std::find(moves.begin(), moves.end(), candidate);
        ASSERT_NE(it, moves.end());
        // Keep this test on the move-search path using the ordinary TT veto.
        tt.store(tt.probe(position().tt_key(), ply()), tc.tt_move, -1001, 4, TTBound::UpperBound);
        for (auto move = moves.begin(); move != it; ++move)
            store_child(*move, 2100, 3);
        store_child(candidate, 900, 3);
        EXPECT_EQ(search(-2000, -1000, 4), -900);
#if LATRUNCULI_SEARCH_STATS
        EXPECT_EQ(counters().lmr_tries[0], 0U);
#endif
    }
}

TEST_F(SearchTest, StoppedSearchReturnsAlphaSentinel) {
    Board board{board_test::fen::quiet_black_to_move};
    load(board);
    SearchThreadTestAccess::request_stop(thread);
    EXPECT_EQ(search(-123, 456, 2), -123);
}

} // namespace search
