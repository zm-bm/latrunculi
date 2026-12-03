#include <array>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include "board/board.hpp"
#include "core/constants.hpp"
#include "eval/evaluation.hpp"
#include "search/parameters.hpp"
#include "search/tt.hpp"
#include "support/board_fixtures.hpp"
#include "support/board_snapshot.hpp"
#include "support/search_fixture.hpp"
#include "support/search_parameters.hpp"

namespace search {

namespace {

class QuiescenceTest : public SearchTest {
protected:
    void load(const Board& board) {
        tt.clear();
        configure(board);
    }

    Score search(Score alpha, Score beta) {
        return SearchTestAccess::quiescence<NodeType::NonPv>(worker, alpha, beta, ply());
    }

    Score pv_search(Score alpha, Score beta, PV& pv) {
        const Score value = SearchTestAccess::quiescence<NodeType::Pv>(worker, alpha, beta, ply());
        pv = SearchTestAccess::frames(worker)[ply()].pv;
        return value;
    }

    Score depth_zero(Score alpha, Score beta) {
        return SearchTestAccess::alphabeta<NodeType::NonPv>(worker, alpha, beta, 0, ply());
    }
};

} // namespace

TEST_F(QuiescenceTest, DepthZeroDispatchesToQuiescence) {
    Board board{"k7/8/8/8/8/8/4r3/K2Q4 w - - 0 1"};
    load(board);

    const Score static_eval = eval::evaluate(position());
    EXPECT_GT(depth_zero(-scores::inf, scores::inf), static_eval);
    EXPECT_GT(worker.node_count(), 1U);

#if LATRUNCULI_SEARCH_STATS
    EXPECT_GT(counters().qnodes[0], 0U);
#endif
}

TEST_F(QuiescenceTest, TerminatesDrawAndMaxPlyWithoutTtStore) {
    constexpr auto drawn = board_test::fen::kings_only;

    Board depth_zero_draw{drawn};
    load(depth_zero_draw);
    EXPECT_EQ(depth_zero(-scores::inf, scores::inf), scores::draw);
    EXPECT_EQ(worker.node_count(), 1U);
    EXPECT_FALSE(record().has_value());

    Board qsearch_draw{drawn};
    load(qsearch_draw);
    EXPECT_EQ(search(-scores::inf, scores::inf), scores::draw);
    EXPECT_EQ(worker.node_count(), 1U);
    EXPECT_FALSE(record().has_value());

    Board max_ply{board_test::fen::quiet_black_to_move};
    load(max_ply);
    ply() = engine::max_search_ply;
    auto& terminal = SearchTestAccess::frames(worker)[ply()];
    terminal.pv.update(Move{E2, E4}, PV{});
    const PV saved_pv = terminal.pv;
    EXPECT_EQ(search(-scores::inf, scores::inf), eval::evaluate(position()));
    EXPECT_EQ(terminal.pv, saved_pv);
    SearchTestAccess::set_nodes(worker, 0);
    PV pv;
    EXPECT_EQ(pv_search(-scores::inf, scores::inf, pv), eval::evaluate(position()));
    EXPECT_TRUE(terminal.pv.empty());
    EXPECT_TRUE(pv.empty());
    EXPECT_EQ(worker.node_count(), 1U);
    EXPECT_FALSE(record().has_value());
}

TEST_F(QuiescenceTest, AdjudicatesFiftyMoveBoundaryBeforeTtAndMaxPly) {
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
        EXPECT_EQ(search(-1, 0), tc.value);
        PV pv;
        EXPECT_EQ(pv_search(-scores::inf, scores::inf, pv), tc.value);
    }
}

TEST_F(QuiescenceTest, StandPatFailHighStoresLowerBound) {
    Board board{board_test::fen::quiet_black_to_move};
    load(board);

    const Score static_eval = eval::evaluate(position());
    EXPECT_EQ(search(static_eval - 100, static_eval), static_eval);

    const auto stored = record();
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->score, static_eval);
    EXPECT_EQ(stored->depth, 0);
    EXPECT_EQ(stored->bound, TTBound::LowerBound);
    EXPECT_EQ(stored->move, NULL_MOVE);
}

TEST_F(QuiescenceTest, HandlesCheckEvasionsAndCheckmate) {
    Board evasion_board{board_test::fen::one_legal_evasion};
    load(evasion_board);
    const Move evasion = find_move("a8b8");
    ASSERT_FALSE(evasion.is_null());
    const Score expected = -with_move(evasion, [&] { return search(-scores::inf, scores::inf); });

    load(evasion_board);
    const auto before = board_test::snapshot_board(position());
    EXPECT_EQ(search(-scores::inf, scores::inf), expected);
    board_test::expect_same_board_snapshot(position(), before);

    Board mate{"7k/6Q1/6K1/8/8/8/8/8 b - - 0 1"};
    load(mate);
    ply() = 3;
    EXPECT_EQ(search(-scores::inf, scores::inf), -scores::mate + 3);

    const auto stored = record();
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->score, -scores::mate + ply());
    EXPECT_EQ(stored->bound, TTBound::Exact);
    EXPECT_EQ(stored->move, NULL_MOVE);
}

TEST_F(QuiescenceTest, PvSearchRebuildsContinuationWithRetainedTt) {
    Board board{"k7/8/8/8/8/8/4r3/K2Q4 w - - 0 1"};
    load(board);
    const auto before = board_test::snapshot_board(position());
    const Move capture = find_move("d1e2");
    ASSERT_FALSE(capture.is_null());

    PV cold_pv;
    const Score value = pv_search(-scores::inf, scores::inf, cold_pv);
    EXPECT_GT(value, eval::evaluate(position()));
    ASSERT_EQ(cold_pv.size(), 1);

    const auto stored = record();
    ASSERT_TRUE(stored.has_value());
    ASSERT_EQ(stored->bound, TTBound::Exact);

    PV warm_pv;
    EXPECT_EQ(pv_search(-scores::inf, scores::inf, warm_pv), value);
    ASSERT_EQ(warm_pv.size(), 1);
    EXPECT_EQ(warm_pv.front(), capture);
    board_test::expect_same_board_snapshot(position(), before);
}

TEST_F(QuiescenceTest, QuietPositionHasEmptyPvAndRemainsUnchanged) {
    load(Board{});
    const auto before = board_test::snapshot_board(position());
    PV pv;
    EXPECT_EQ(pv_search(-scores::inf, scores::inf, pv), eval::evaluate(position()));
    EXPECT_TRUE(pv.empty());
    board_test::expect_same_board_snapshot(position(), before);
}

TEST_F(QuiescenceTest, UsesEligibleTtCutoffs) {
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
        load(board);
        tt.store(tt.probe(position().tt_key(), ply()), NULL_MOVE, tc.score, 0, tc.bound);
        EXPECT_EQ(search(tc.alpha, tc.beta), tc.score);

#if LATRUNCULI_SEARCH_STATS
        EXPECT_EQ(counters().q_tt_probes[0], 1U);
        EXPECT_EQ(counters().q_tt_hits[0], 1U);
        EXPECT_EQ(counters().q_tt_cutoffs[0], 1U);
#endif
    }
}

TEST_F(QuiescenceTest, IgnoresQuietNoncheckingTtMove) {
    Board baseline_board{board_test::fen::perft_position_3};
    load(baseline_board);
    const Score baseline = search(-scores::inf, scores::inf);

    Board board{board_test::fen::perft_position_3};
    load(board);
    const Move quiet{E2, E3};
    ASSERT_TRUE(position().is_pseudo_legal(quiet));
    ASSERT_FALSE(position().is_capture(quiet));
    tt.store(tt.probe(position().tt_key(), ply()),
             quiet,
             -scores::inf + 1000,
             0,
             TTBound::LowerBound);

    EXPECT_EQ(search(-scores::inf, scores::inf), baseline);
}

TEST_F(QuiescenceTest, StoresWindowClassifiedTtBounds) {
    constexpr auto tactical = "k7/8/8/8/8/8/4r3/K2Q4 w - - 0 1";

    Board exact_source{tactical};
    load(exact_source);
    const Score static_eval = eval::evaluate(position());
    const Score exact = search(-scores::inf, scores::inf);
    ASSERT_GT(exact, static_eval);

    Board lower_board{tactical};
    load(lower_board);
    const Score beta = static_eval + std::max(1, (exact - static_eval) / 2);
    EXPECT_GE(search(beta - 100, beta), beta);
    auto stored = record();
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->bound, TTBound::LowerBound);
    EXPECT_FALSE(stored->move.is_null());

    Board upper_board{board_test::fen::quiet_black_to_move};
    load(upper_board);
    const Score upper_eval = eval::evaluate(position());
    EXPECT_LT(search(upper_eval + 1, upper_eval + 100), upper_eval + 1);
    stored = record();
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->bound, TTBound::UpperBound);
    EXPECT_EQ(stored->move, NULL_MOVE);

    Board exact_board{tactical};
    load(exact_board);
    EXPECT_GT(search(static_eval - 1, scores::inf), static_eval);
    stored = record();
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->bound, TTBound::Exact);
    EXPECT_FALSE(stored->move.is_null());
}

TEST_F(QuiescenceTest, PvNodeIgnoresLowerTtBound) {
    const Board board{board_test::fen::quiet_black_to_move};
    load(board);
    PV baseline_pv;
    const Score baseline = pv_search(-scores::inf, scores::inf, baseline_pv);

    const Score alpha = baseline - 100;
    const Score beta = baseline + 100;
    const Score bogus = beta + 25;

    load(board);
    tt.store(tt.probe(position().tt_key(), ply()), NULL_MOVE, bogus, 0, TTBound::LowerBound);
    PV pv;
    EXPECT_EQ(pv_search(alpha, beta, pv), baseline);
}

TEST_F(QuiescenceTest, PvNodePropagatesToChildTtPolicy) {
    constexpr auto tactical = "k7/8/8/8/8/8/4r3/K2Q4 w - - 0 1";
    Board baseline_board{tactical};
    load(baseline_board);

    const Score static_eval = eval::evaluate(position());
    const Score alpha = static_eval - 100;
    const Score beta = static_eval + 500;
    PV baseline_pv;
    const Score baseline = pv_search(alpha, beta, baseline_pv);

    Board bounded_board{tactical};
    load(bounded_board);
    const Move capture = find_move("d1e2");
    ASSERT_FALSE(capture.is_null());
    with_move(capture, [&] {
        tt.store(tt.probe(position().tt_key(), ply()),
                 NULL_MOVE,
                 -static_eval + 10,
                 0,
                 TTBound::LowerBound);
    });

    PV pv;
    EXPECT_EQ(pv_search(alpha, beta, pv), baseline);

#if LATRUNCULI_SEARCH_STATS
    EXPECT_GT(counters().q_tt_probes[1], 0U);
    EXPECT_GT(counters().q_tt_hits[1], 0U);
    EXPECT_EQ(counters().q_tt_cutoffs[1], 0U);
#endif
}

TEST_F(QuiescenceTest, CaptureGainPruningReturnsUpperEstimateWithoutPv) {
    load(Board{"1n2k1nr/8/8/3p4/4P3/8/8/RN2K1N1 w - - 0 1"});
    const Score stand_pat = eval::evaluate(position());
    const Score estimate = stand_pat + 171 + default_parameters.qcapture_margin;

    PV pv;
    EXPECT_EQ(pv_search(estimate + 1, estimate + 2, pv), estimate);
    EXPECT_EQ(worker.node_count(), 1U);
    EXPECT_EQ(pv.size(), 0);
    const auto stored = record();
    ASSERT_TRUE(stored);
    EXPECT_EQ(stored->bound, TTBound::UpperBound);
    EXPECT_EQ(stored->score, estimate);
}

TEST_F(QuiescenceTest, CaptureGainScalesSharedPricesAtPruningBoundary) {
    // Integer-scaled capture gains for pawn, knight, bishop, rook, and queen.
    for (const auto& [symbol, gain] :
         {std::pair{'p', 171}, {'n', 617}, {'b', 660}, {'r', 1124}, {'q', 2119}}) {
        SCOPED_TRACE(symbol);
        const Board board{std::string("1n2k1nr/8/8/3") + symbol + "4/4P3/8/8/RN2K1N1 w - - 0 1"};
        const Score estimate = eval::evaluate(board) + gain + default_parameters.qcapture_margin;
        load(board);
        EXPECT_EQ(search(estimate + 1, estimate + 2), estimate);
        EXPECT_EQ(worker.node_count(), 1U);
        load(board);
        search(estimate, estimate + 1);
        EXPECT_GT(worker.node_count(), 1U);
    }
}

TEST_F(QuiescenceTest, CapturePruningRequiresQueenOrMultipleNonPawnPieces) {
    struct Case {
        const char* white;
        const char* black;
        bool prunes;
    };
    for (const auto& [white, black, prunes] : std::array{
             Case{"4K3", "1n2k1n1", false},
             Case{"1N2K3", "1n2k1n1", false},
             Case{"R3K3", "1n2k1n1", false},
             Case{"4KQ2", "1n2k1n1", true},
             Case{"1N2K1N1", "1n2k1n1", true},
             Case{"1N2K1N1", "4k3", false},
             Case{"1N2K1N1", "1n2k3", false},
             Case{"1N2K1N1", "4k2r", false},
             Case{"1N2K1N1", "4k1q1", true}}) {
        SCOPED_TRACE(std::string(white) + " / " + black);
        load(Board{std::string(black) + "/8/8/3p4/4P3/8/8/" + white + " w - - 0 1"});
        const Score alpha =
            eval::evaluate(position()) + 171 + default_parameters.qcapture_margin + 1;
        search(alpha, alpha + 1);
        EXPECT_EQ(worker.node_count() == 1U, prunes);
    }
}

TEST_F(QuiescenceTest, CapturePruningChecksOpponentsRemainingMaterial) {
    for (const char victim : {'n', 'b', 'r', 'q'}) {
        for (const auto& [remaining, prunes] :
             {std::pair{"4k3", false},
              {"1n2k3", false},
              {"4k2r", false},
              {"1n2k1n1", true},
              {"4k1q1", true}}) {
            SCOPED_TRACE(std::string(remaining) + " / " + victim);
            load(Board{std::string(remaining) + "/8/8/3" + victim + "4/4P3/8/8/1N2K1N1 w - - 0 1"});
            const Move capture = find_move("e4d5");
            ASSERT_FALSE(capture.is_null());
            const Score alpha = eval::evaluate(position())
                + material::piece_values[position().captured_piece_type(capture)] * 520 / 303
                + default_parameters.qcapture_margin
                + 1;
            search(alpha, alpha + 1);
            EXPECT_EQ(worker.node_count() == 1U, prunes);
        }
    }
}

#if LATRUNCULI_TUNING
TEST(QuiescenceTuningTest, ActivePiecePricesControlSeeAndCapturePruning) {
    const Board board{"1n2k1nr/8/8/3n4/4P3/8/8/RN2K1N1 w - - 0 1"};
    const Move capture{E4, D5};
    constexpr int threshold = 300;
    const Score alpha = eval::evaluate(board) + 500 + default_parameters.qcapture_margin;
    ScopedSearchParameters settings;
    RecordingSearchReporter reporter;
    ThreadPool pool(1, reporter);
    auto& worker = SearchThreadTestAccess::worker(pool);
    Limits limits;
    limits.depth = 4;
    for (const int knight_value : {250, 375}) {
        parameters.piece_values[KNIGHT] = knight_value;
        ASSERT_TRUE(valid_parameters(parameters));
        pool.clear_search_state();
        worker.configure_search(board, limits, SearchClock::now());
        SearchTestAccess::reset(worker);
        EXPECT_EQ(board.see_ge(capture, threshold, parameters.piece_values),
                  knight_value >= threshold);
        SearchTestAccess::quiescence<NodeType::NonPv>(worker, alpha, alpha + 1, 0);
        EXPECT_EQ(worker.node_count() == 1U, knight_value < threshold);
    }
}
#endif

TEST_F(QuiescenceTest, CaptureGainPreservesCheckingMateFarBelowAlpha) {
    load(Board{"rn3rk1/5ppp/8/8/8/3B4/8/RN2K1NQ w - - 0 1"});
    const Score alpha = eval::evaluate(position()) + 5000;
    PV pv;
    EXPECT_EQ(pv_search(alpha, alpha + 1, pv), scores::mate - 1);
    ASSERT_GT(pv.size(), 0);
    EXPECT_EQ(pv.front(), Move(H1, H7));
}

} // namespace search
