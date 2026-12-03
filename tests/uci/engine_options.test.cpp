#include "support/engine_test_fixture.hpp"

#include <string>

#include "core/move.hpp"
#include "search/tt.hpp"
#if LATRUNCULI_TUNING
#include <algorithm>

#include "eval/evaluation.hpp"
#include "support/search_test_access.hpp"
#include "support/search_thread_test_access.hpp"
#endif
#include "gtest/gtest.h"

using EngineOptionsTest = EngineTest;

TEST_F(EngineOptionsTest, IdentificationKeepsDefaultsAfterConfigurationChanges) {
    ASSERT_TRUE(execute("uci"));
    const std::string original = output.str();
    ASSERT_TRUE(execute("setoption name Hash value 8"));
    ASSERT_TRUE(execute("setoption name Threads value 2"));
    ASSERT_TRUE(execute("setoption name Ponder value true"));
#if LATRUNCULI_TUNING
    ASSERT_TRUE(execute("setoption name QCaptureMargin value 222"));
    EXPECT_EQ(search::parameters.qcapture_margin, 222);
#endif
    EXPECT_EQ(options().hash, 8);
    EXPECT_EQ(options().threads, 2);
    EXPECT_TRUE(options().ponder);
    output.str("");
    ASSERT_TRUE(execute("uci"));
    EXPECT_EQ(output.str(), original);
}

TEST_F(EngineOptionsTest, CommandWhitespaceIsNormalizedBeforeOptionValidation) {
    ASSERT_TRUE(execute("  setoption  name Threads  value \t2  "));
    EXPECT_EQ(options().threads, 2);
    ASSERT_TRUE(execute("setoption name Threads value +3"));
    EXPECT_EQ(options().threads, 2);
    EXPECT_NE(output.str().find("error:"), std::string::npos);
}

TEST_F(EngineOptionsTest, PonderOptionValuesAreCaseInsensitive) {
    EXPECT_TRUE(execute("setoption name pOnDeR value ON"));
    EXPECT_TRUE(options().ponder);

    EXPECT_TRUE(execute("setoption name PONDER value oFf"));
    EXPECT_FALSE(options().ponder);
}

TEST_F(EngineOptionsTest, HashOptionResizesAndClearHashClearsTT) {
    ASSERT_TRUE(execute("setoption name Hash value 8"));
    ASSERT_EQ(options().hash, 8);
    ASSERT_EQ(search::tt.capacity_mb(), 8U);

    search::tt.store(
        search::tt.probe(board().tt_key(), 0),
        Move(Square::E2, Square::E4),
        42,
        3,
        search::TTBound::Exact);
    ASSERT_TRUE(search::tt.probe(board().tt_key(), 0).record.has_value());

    EXPECT_TRUE(execute("setoption name Clear Hash"));

    EXPECT_FALSE(search::tt.probe(board().tt_key(), 0).record.has_value());
}

#if LATRUNCULI_TUNING
TEST_F(EngineOptionsTest, TempoBonusUpdatesExistingPositionAndClearsTt) {
    ASSERT_TRUE(execute("uci"));
    EXPECT_NE(output.str().find("option name TempoBonus type spin default 28 min -30000 max 30000"),
              std::string::npos);
    const auto raw = eval::raw(board().neural_state(), board().side_to_move());
    const Score without_tempo = eval::evaluate(board()) - search::default_parameters.tempo_bonus;

    for (int tempo : {-30000, -16, 0, 64, 30000}) {
        SCOPED_TRACE(tempo);
        search::tt.store(
            search::tt.probe(board().tt_key(), 0),
            Move(E2, E4),
            42,
            3,
            search::TTBound::Exact,
            123);
        ASSERT_TRUE(execute("setoption name TempoBonus value " + std::to_string(tempo)));
        EXPECT_EQ(search::parameters.tempo_bonus, tempo);
        EXPECT_EQ(eval::adapt(0), tempo);
        EXPECT_EQ(eval::evaluate(board()),
                  std::clamp(without_tempo + tempo, -eval::static_limit, eval::static_limit));
        EXPECT_EQ(eval::raw(board().neural_state(), board().side_to_move()), raw);
        EXPECT_FALSE(search::tt.probe(board().tt_key(), 0).record);
    }

    for (const char* value : {"-30001", "30001"}) {
        output.str("");
        ASSERT_TRUE(execute(std::string("setoption name TempoBonus value ") + value));
        EXPECT_NE(output.str().find("error:"), std::string::npos);
        EXPECT_EQ(search::parameters.tempo_bonus, 30000);
    }
}

TEST_F(EngineOptionsTest, TuningUpdatesClearSearchStateAndSurviveNewGames) {
    auto& worker = SearchThreadTestAccess::worker(thread_pool());
    auto& history = SearchTestAccess::history(worker);
    const Move move{E2, E4};
    history.update_quiet(history.context_for(board(), 0), board(), move, 100);
    search::tt.store(search::tt.probe(board().tt_key(), 0), move, 42, 3, search::TTBound::Exact);
    ASSERT_TRUE(execute("setoption name QCaptureMargin value 222"));
    EXPECT_EQ(search::parameters.qcapture_margin, 222);
    EXPECT_EQ(history.base_quiet_score(WHITE, move), 0);
    EXPECT_FALSE(search::tt.probe(board().tt_key(), 0).record);
    ASSERT_TRUE(execute("ucinewgame"));
    for (const int count : {2, 1, 3}) {
        ASSERT_TRUE(execute("setoption name Threads value " + std::to_string(count)));
        ASSERT_EQ(thread_pool().thread_count(), static_cast<size_t>(count));
        ASSERT_TRUE(execute("setoption name QCaptureMargin value " + std::to_string(222 + count)));
        ASSERT_TRUE(execute("setoption name Ponder value true"));
        ASSERT_TRUE(execute("go depth 4"));
        thread_pool().wait();
        EXPECT_EQ(search::parameters.qcapture_margin, 222 + count);
    }
}

TEST_F(EngineOptionsTest, ActiveSearchAndInvalidTuningValuesCannotChangeSettings) {
    execute("go infinite");
    execute("setoption name QCaptureMargin value 222");
    EXPECT_EQ(search::parameters.qcapture_margin, search::default_parameters.qcapture_margin);
    EXPECT_NE(output.str().find("error:"), std::string::npos);
    execute("stop");
    thread_pool().wait();

    auto& history = SearchTestAccess::history(SearchThreadTestAccess::worker(thread_pool()));
    const Move move{E2, E4};
    history.update_quiet(history.context_for(board(), 0), board(), move, 100);
    const int score = history.base_quiet_score(WHITE, move);
    search::tt.store(search::tt.probe(board().tt_key(), 0), move, 42, 3, search::TTBound::Exact);
    execute("setoption name NullMoveSurplusPerPly value 0");
    EXPECT_EQ(search::parameters.null_move_surplus_per_ply,
              search::default_parameters.null_move_surplus_per_ply);
    EXPECT_EQ(history.base_quiet_score(WHITE, move), score);
    EXPECT_TRUE(search::tt.probe(board().tt_key(), 0).record);
    execute("setoption name NullMoveSurplusPerPly value 150");
    EXPECT_EQ(search::parameters.null_move_surplus_per_ply, 150);
}

TEST_F(EngineOptionsTest, MissingAndInvalidTuningValuesPreserveSettingsAndSearchState) {
    ASSERT_TRUE(execute("setoption name QCaptureMargin value 222"));
    auto& history = SearchTestAccess::history(SearchThreadTestAccess::worker(thread_pool()));
    const Move move{E2, E4};
    history.update_quiet(history.context_for(board(), 0), board(), move, 100);
    const int score = history.base_quiet_score(WHITE, move);
    search::tt.store(search::tt.probe(board().tt_key(), 0), move, 42, 3, search::TTBound::Exact);

    for (const auto& command :
         {"setoption name QCaptureMargin",
          "setoption name QCaptureMargin value",
          "setoption name QCaptureMargin value 12 extra",
          "setoption name LmrQuietDivisor",
          "setoption name LmrQuietDivisor value",
          "setoption name LmrQuietDivisor value nan",
          "setoption name UnknownParameter"}) {
        SCOPED_TRACE(command);
        output.str("");
        ASSERT_TRUE(execute(command));
        EXPECT_NE(output.str().find("error:"), std::string::npos);
        EXPECT_EQ(search::parameters.qcapture_margin, 222);
        EXPECT_EQ(search::parameters.lmr_quiet_divisor,
                  search::default_parameters.lmr_quiet_divisor);
        EXPECT_EQ(history.base_quiet_score(WHITE, move), score);
        EXPECT_TRUE(search::tt.probe(board().tt_key(), 0).record);
    }
}

#endif

TEST_F(EngineOptionsTest, MalformedOptionsPreserveConfiguredThreads) {
    ASSERT_TRUE(execute("setoption name tHrEaDs value 2"));
    ASSERT_EQ(options().threads, 2);
    ASSERT_EQ(thread_pool().thread_count(), 2U);
    for (const auto command : {
             "setoption",
             "setoption abc",
             "setoption name",
             "setoption name abc",
             "setoption name Threads",
             "setoption name Threads abc",
             "setoption name Threads value",
             "setoption name Threads value abc",
             "setoption name Threads value 2 extra",
             "setoption name Threads value -1",
             "setoption name Threads value 0",
             "setoption name Threads value 99999",
             "setoption name Clear Hash value",
         }) {
        SCOPED_TRACE(command);
        output.str("");
        EXPECT_TRUE(execute(command));
        EXPECT_EQ(options().threads, 2);
        EXPECT_EQ(thread_pool().thread_count(), 2U);
        EXPECT_NE(output.str().find("error:"), std::string::npos) << output.str();
    }
}
