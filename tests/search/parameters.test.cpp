#include "search/parameters.hpp"

#include <type_traits>

#if LATRUNCULI_TUNING
#include <array>
#include <format>
#include <sstream>
#include <utility>

#include <gtest/gtest.h>

#include "movegen/moves.hpp"
#include "search/history_learning.hpp"
#include "support/search_parameters.hpp"
#include "support/search_reporter.hpp"
#include "support/search_test_access.hpp"
#include "support/search_thread_test_access.hpp"
#endif

namespace search {

#if LATRUNCULI_TUNING
static_assert(!std::is_const_v<decltype(parameters)>);
#else
static_assert(std::is_const_v<std::remove_reference_t<decltype(parameters)>>);
static_assert(&parameters == &default_parameters);
static_assert(parameters.qcapture_margin == default_parameters.qcapture_margin);
#endif

} // namespace search

#if LATRUNCULI_TUNING
class SearchParametersTest : public ::testing::Test {
protected:
    ScopedSearchParameters settings;
};

TEST_F(SearchParametersTest, MetadataReportsDefaultsAndLimitsWithoutCampaignPolicy) {
    search::parameters.null_move_surplus_per_ply = 150;
    search::parameters.futility_margin[1] = 300;
    std::ostringstream output;
    search::export_parameters(output);
    EXPECT_NE(output.str().find("latrunculi.search-parameters.v1"), std::string::npos);
    EXPECT_NE(
        output.str().find(
            "\"name\":\"TempoBonus\",\"type\":\"int\",\"default\":28,\"min\":-30000,\"max\":30000"),
        std::string::npos);
    EXPECT_NE(output.str().find(std::format(
                  "\"name\":\"NullMoveSurplusPerPly\",\"type\":\"int\",\"default\":{},\"min\":1",
                  search::default_parameters.null_move_surplus_per_ply)),
              std::string::npos);
    EXPECT_EQ(output.str().find("c_end"), std::string::npos);
    EXPECT_EQ(output.str().find("iterations"), std::string::npos);
    EXPECT_NE(search::parameter_declarations().find(std::format(
                  "FutilityMargin1 type spin default {} min 0 max 30000",
                  search::default_parameters.futility_margin[1])),
              std::string::npos);
}

TEST_F(SearchParametersTest, InvalidCandidateChangesLeaveActiveSettingsUnchanged) {
    search::Parameters a;
    ASSERT_TRUE(search::set_parameter(a, "fUtilityMargin1", "300"));
    EXPECT_EQ(a.futility_margin[1], 300);
    EXPECT_EQ(search::parameters.futility_margin[1], search::default_parameters.futility_margin[1]);
    for (const char* value :
         {"", "nan", "inf", "12 extra", "3.5", "999999999999999999", "-1", "30001"}) {
        EXPECT_THROW(search::set_parameter(a, "FutilityMargin1", value), std::exception);
        EXPECT_EQ(a.futility_margin[1], 300);
    }
    EXPECT_THROW(search::set_parameter(a, "NullMoveSurplusPerPly", "0"), std::out_of_range);
    EXPECT_EQ(a.null_move_surplus_per_ply, search::default_parameters.null_move_surplus_per_ply);
    EXPECT_FALSE(search::set_parameter(a, "Unknown", "12"));
}

TEST_F(SearchParametersTest, SettingsPersistAcrossPoolCreationResizeAndSearch) {
    search::parameters.qcapture_margin = 222;
    RecordingSearchReporter reporter;
    search::Limits limits;
    limits.depth = 3;
    for (int lifetime = 0; lifetime < 2; ++lifetime) {
        search::ThreadPool pool(1, reporter);
        EXPECT_EQ(search::parameters.qcapture_margin, 222);
        for (int count : {2, 1, 2}) {
            pool.resize(count);
            pool.start_search(Board{}, limits);
            pool.wait();
            EXPECT_EQ(search::parameters.qcapture_margin, 222);
        }
    }
}

TEST_F(SearchParametersTest, CampaignBoundaryCombinationsKeepLegalSearchResults) {
    constexpr std::array names{
        "FutilityMargin1",
        "FutilityMargin2",
        "FutilityMargin3",
        "RazorMargin1",
        "RazorMargin2",
        "RazorMargin3",
        "NullMoveSurplusPerPly",
        "QCaptureMargin"};
    constexpr std::array lows{125, 200, 275, 250, 450, 900, 100, 475};
    constexpr std::array highs{375, 600, 825, 750, 1350, 2700, 300, 775};
    RecordingSearchReporter reporter;
    search::ThreadPool pool(1, reporter);
    search::Limits limits;
    limits.depth = 5;
    limits.nodes = 12000;
    Board position{"r1bq1r1k/p1pnbpp1/1p2p3/6p1/3PB3/5N2/PPPQ1PPP/2KR3R w - - 0 1"};
    for (unsigned pattern = 0; pattern < 4; ++pattern) {
        for (unsigned i = 0; i < names.size(); ++i)
            ASSERT_TRUE(search::set_parameter(
                search::parameters,
                names[i],
                std::to_string(
                    (pattern == 1 || (pattern >= 2 && (i + pattern) % 2)) ? highs[i] : lows[i])));
        ASSERT_TRUE(search::valid_parameters(search::parameters));
        pool.clear_search_state();
        reporter.clear();
        pool.start_search(position, limits);
        pool.wait();
        ASSERT_EQ(reporter.best_moves.size(), 1U);
        EXPECT_TRUE(position.is_legal_move(reporter.best_moves.front()));
    }
}

TEST_F(SearchParametersTest, FractionalOptionsAndPiecePricesAreValidatedAtomically) {
    search::Parameters p;
    ASSERT_TRUE(search::set_parameter(p, "LmrQuietDivisor", "2.375"));
    EXPECT_DOUBLE_EQ(p.lmr_quiet_divisor, 2.375);
    for (const char* value : {"nan", "inf", "0", "2.5 extra", "1e309"}) {
        EXPECT_THROW(search::set_parameter(p, "LmrQuietDivisor", value), std::exception);
        EXPECT_DOUBLE_EQ(p.lmr_quiet_divisor, 2.375);
    }
    ASSERT_TRUE(search::set_parameter(p, "KnightValue", "375"));
    EXPECT_THROW(search::set_parameter(p, "KnightValue", "376"), std::out_of_range);
    EXPECT_EQ(p.piece_values[KNIGHT], 375);
    EXPECT_TRUE(search::valid_parameters(p));
    EXPECT_FALSE(search::set_parameter(p, "SeeKnight", "360"));
    for (const auto& [piece, value] :
         {std::pair{NO_PIECETYPE, 1},
          {PAWN, 101},
          {KING, 1},
          {KNIGHT, 376},
          {BISHOP, 374},
          {ROOK, 499},
          {QUEEN, 899}}) {
        auto invalid = p;
        invalid.piece_values[piece] = value;
        EXPECT_FALSE(search::valid_parameters(invalid));
    }
    p.piece_values[PAWN] = 101;
    EXPECT_FALSE(search::valid_parameters(p));
}

TEST_F(SearchParametersTest, WorkerConsumersUseProcessWideSettings) {
    search::Parameters p;
    p.piece_values[ROOK] = 900;
    p.piece_values[QUEEN] = 900;
    p.capture_history_divisor = 24;
    p.capture_learning_rate = 23;
    p.capture_depth_squared_limit = 20;
    const Board board("7k/8/2p5/3r4/4Q3/8/8/K7 w - - 0 1");
    const Move capture(E4, D5);
    RecordingSearchReporter reporter;
    ASSERT_TRUE(search::valid_parameters(p));
    search::parameters = p;
    search::ThreadPool pool(2, reporter);
    for (int count : {2, 1, 3}) {
        pool.resize(count);
        for (int i = 0; i < count; ++i) {
            auto& worker = SearchThreadTestAccess::worker(pool, i);
            auto& history = SearchTestAccess::history(worker);
            history.clear();
            // With the default history divisor, this capture fails its SEE threshold.
            history.update_capture(board, capture, -search::History::CaptureMaxScore);
            const auto context = history.context_for(board, 0);
            movegen::MainSearchMoves moves(board, history, context);
            EXPECT_EQ(moves.next(), capture);
            movegen::QuiescenceMoves captures(board, history);
            EXPECT_EQ(captures.next(), capture);
            history.clear();
            search::Instrumentation<> stats;
            search::HistoryLearning learning(board, history, context, 5, stats);
            learning.learn_from_cutoff(capture, true);
            EXPECT_EQ(history.capture_score(board, capture), 460);
        }
    }
}

TEST_F(SearchParametersTest, MoveStagesUseTheSameTunedPiecePricesAsCaptureOrdering) {
    const Board board("7k/8/2p5/3r4/4Q3/8/8/K7 w - - 0 1");
    const Move capture(E4, D5);
    ASSERT_TRUE(board.is_legal_move(capture));
    search::History defaults;
    auto context = defaults.context_for(board, 0);
    {
        movegen::MainSearchMoves baseline(board, defaults, context);
        EXPECT_NE(baseline.next(), capture);
    }

    search::Parameters p;
    p.piece_values[ROOK] = 900;
    p.piece_values[QUEEN] = 900;
    ASSERT_TRUE(search::valid_parameters(p));
    search::History history;
    auto tuned_context = history.context_for(board, 0);
    search::parameters = p;
    movegen::MainSearchMoves tuned(board, history, tuned_context);
    EXPECT_EQ(tuned.next(), capture);
}
#endif
