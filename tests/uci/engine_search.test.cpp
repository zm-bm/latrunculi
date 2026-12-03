#include "support/engine_test_fixture.hpp"

#include <chrono>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "board/board.hpp"
#include "search/tt.hpp"
#include "support/board_fixtures.hpp"
#include "support/search_test_access.hpp"
#include "support/search_thread_test_access.hpp"
#include "gtest/gtest.h"

class EngineSearchTest : public EngineTest {
protected:
    static constexpr auto progress_timeout = std::chrono::seconds(10);

    int count_output_lines_starting_with(std::string_view prefix) const {
        std::istringstream lines{output.str()};
        std::string line;
        int count = 0;

        while (std::getline(lines, line)) {
            if (line.starts_with(prefix))
                ++count;
        }

        return count;
    }

    bool wait_for_reported_depth(int depth, std::chrono::milliseconds timeout = progress_timeout) {
        const auto has_reported_depth = [&] {
            const std::string transcript = output.str();
            const auto last_newline = transcript.rfind('\n');
            if (last_newline == std::string::npos)
                return false;
            std::istringstream lines{transcript.substr(0, last_newline + 1)};
            for (std::string line; std::getline(lines, line);) {
                if (!line.starts_with("info depth "))
                    continue;
                std::istringstream fields{line.substr(11)};
                int reported_depth = 0;
                if (fields >> reported_depth && reported_depth >= depth)
                    return true;
            }
            return false;
        };
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline) {
            if (has_reported_depth())
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (has_reported_depth())
            return true;
        // Finish cleanup before the caller reports a fatal assertion.
        thread_pool().request_stop();
        thread_pool().wait();
        return false;
    }
};

TEST_F(EngineSearchTest, GoNormalizesNumericLimitsAtThePoolBoundary) {
    ASSERT_TRUE(execute("setoption name Threads value 2"));
    for (int depth : {-3, 999}) {
        SCOPED_TRACE(depth);
        ASSERT_TRUE(execute(std::format(
            "go depth {} movetime -50 nodes 0 wtime -1 btime -2 winc -3 binc -4 "
            "movestogo 0 mate 0 searchmoves e2e4",
            depth)));
        thread_pool().wait();

        for (size_t i = 0; i < thread_pool().thread_count(); ++i) {
            SCOPED_TRACE(i);
            const auto& limits =
                SearchTestAccess::limits(SearchThreadTestAccess::worker(thread_pool(), i));
            EXPECT_EQ(limits.depth, depth < 1 ? 1 : search::Limits::max_depth);
            EXPECT_EQ(limits.movetime, Milliseconds{1});
            EXPECT_EQ(limits.wtime, Milliseconds{0});
            EXPECT_EQ(limits.btime, Milliseconds{0});
            EXPECT_EQ(limits.winc, Milliseconds{0});
            EXPECT_EQ(limits.binc, Milliseconds{0});
            EXPECT_EQ(limits.movestogo, 1);
            EXPECT_EQ(limits.mate, 1);
            EXPECT_EQ(limits.nodes, 0U);
            EXPECT_EQ(limits.root_moves, std::vector{Move(E2, E4)});
        }
    }
}

TEST_F(EngineSearchTest, ImmediateStopReportsLegalMove) {
    for (const std::string_view command : {"go", "go ponder"}) {
        SCOPED_TRACE(command);
        output.str("");
        output.clear();

        EXPECT_TRUE(execute(std::string(command)));
        EXPECT_TRUE(execute("stop"));
        thread_pool().wait();

        const std::string transcript = output.str();
        EXPECT_EQ(count_output_lines_starting_with("bestmove "), 1) << transcript;
        EXPECT_EQ(transcript.find("bestmove 0000"), std::string::npos) << transcript;
    }
}

TEST_F(EngineSearchTest, InfiniteSearchWaitsForStop) {
    EXPECT_TRUE(execute("go infinite depth 1 nodes 0"));

    ASSERT_TRUE(wait_for_reported_depth(1));

    // Give premature publication an opportunity to appear; this does not
    // establish that the worker has reached its internal wait.
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    EXPECT_TRUE(thread_pool().is_searching());
    EXPECT_EQ(count_output_lines_starting_with("bestmove "), 0);

    EXPECT_TRUE(execute("stop"));
    thread_pool().wait();

    EXPECT_EQ(count_output_lines_starting_with("bestmove "), 1) << output.str();
}

TEST_F(EngineSearchTest, GoDepthReportsFreshFinalInformationBeforeBestmove) {
    ASSERT_TRUE(execute("setoption name Threads value 2"));
    EXPECT_TRUE(execute("go depth 3"));
    thread_pool().wait();

    const std::string transcript = output.str();
    EXPECT_GE(count_output_lines_starting_with("info depth 1 "), 1) << transcript;
    EXPECT_GE(count_output_lines_starting_with("info depth 2 "), 1) << transcript;
    EXPECT_GE(count_output_lines_starting_with("info depth 3 "), 1) << transcript;
    EXPECT_EQ(count_output_lines_starting_with("bestmove "), 1) << transcript;

    const auto depth1 = transcript.find("info depth 1 ");
    const auto depth2 = transcript.find("info depth 2 ");
    const auto depth3 = transcript.find("info depth 3 ");
    const auto bestmove = transcript.find("bestmove ");
    const auto final_info = transcript.rfind("info depth ", bestmove);

    ASSERT_NE(depth1, std::string::npos) << transcript;
    ASSERT_NE(depth2, std::string::npos) << transcript;
    ASSERT_NE(depth3, std::string::npos) << transcript;
    ASSERT_NE(bestmove, std::string::npos) << transcript;
    ASSERT_NE(final_info, std::string::npos) << transcript;
    EXPECT_LT(depth1, depth2) << transcript;
    EXPECT_LT(depth2, depth3) << transcript;
    EXPECT_LT(depth3, bestmove) << transcript;

    const auto final_info_end = transcript.find('\n', final_info);
    ASSERT_NE(final_info_end, std::string::npos) << transcript;
    EXPECT_EQ(final_info_end + 1, bestmove) << transcript;

    const auto nodes_begin = transcript.find(" nodes ", final_info);
    ASSERT_NE(nodes_begin, std::string::npos) << transcript;
    const auto nodes_value = nodes_begin + std::string_view{" nodes "}.size();
    const auto nodes_end = transcript.find(' ', nodes_value);
    ASSERT_NE(nodes_end, std::string::npos) << transcript;
    EXPECT_EQ(std::stoull(transcript.substr(nodes_value, nodes_end - nodes_value)),
              thread_pool().nodes_searched())
        << transcript;
}

TEST_F(EngineSearchTest, GoPopulatesSupportedNumericLimits) {
    ASSERT_TRUE(execute("go unknown depth 3 movetime 20 nodes 1000 wtime 3000 btime 4000 "
                        "winc 12 binc 13 movestogo 5 mate 4"));
    execute("stop");
    thread_pool().wait();
    EXPECT_EQ(output.str().find("error:"), std::string::npos) << output.str();

    const auto& limits = SearchTestAccess::limits(SearchThreadTestAccess::worker(thread_pool()));
    EXPECT_EQ(limits.depth, 3);
    EXPECT_EQ(limits.movetime, Milliseconds{20});
    EXPECT_EQ(limits.nodes, 1000U);
    EXPECT_EQ(limits.wtime, Milliseconds{3000});
    EXPECT_EQ(limits.btime, Milliseconds{4000});
    EXPECT_EQ(limits.winc, Milliseconds{12});
    EXPECT_EQ(limits.binc, Milliseconds{13});
    EXPECT_EQ(limits.movestogo, 5);
    EXPECT_EQ(limits.mate, 4);
}

TEST_F(EngineSearchTest, GoPreservesNumericBoundaries) {
    constexpr auto max_time = std::numeric_limits<Milliseconds::rep>::max();
    for (NodeCount nodes :
         {NodeCount{0}, NodeCount{1} << 40, std::numeric_limits<NodeCount>::max()}) {
        SCOPED_TRACE(nodes);
        ASSERT_TRUE(execute(std::format(
            "go depth {} movetime {} nodes +{}",
            std::numeric_limits<int>::max(),
            max_time,
            nodes)));
        execute("stop");
        thread_pool().wait();
        EXPECT_EQ(output.str().find("error:"), std::string::npos) << output.str();

        const auto& limits =
            SearchTestAccess::limits(SearchThreadTestAccess::worker(thread_pool()));
        EXPECT_EQ(limits.depth, search::Limits::max_depth);
        EXPECT_EQ(limits.movetime, Milliseconds{max_time});
        EXPECT_EQ(limits.nodes, nodes);
    }
}

TEST_F(EngineSearchTest, GoRecoversFromMalformedAndRepeatedNumericValues) {
    const struct {
        std::string_view command;
        int depth = search::Limits::max_depth;
        std::optional<NodeCount> nodes = std::nullopt;
        std::optional<Milliseconds> movetime = std::nullopt;
    } cases[] = {
        {"go depth nodes 42 movetime -50", search::Limits::max_depth, 42, Milliseconds{1}},
        {"go depth 3 depth +4 depth invalid depth movetime 5 movetime 9 movetime bad "
         "nodes 3 nodes 7 nodes -1",
         4,
         7,
         Milliseconds{9}},
        {"go depth 99999999999999999999 nodes 18446744073709551616 "
         "movetime 99999999999999999999"},
        {"go depth +3 nodes +-1 movetime 20ms", 3},
        {"go nodes -0"},
        {"go nodes -1"},
        {"go nodes many movetime nodes 0", search::Limits::max_depth, 0},
        {"go movetime 7 movetime", search::Limits::max_depth, std::nullopt, Milliseconds{7}},
        {"go nodes 1000nodes"},
    };

    for (const auto& test_case : cases) {
        SCOPED_TRACE(test_case.command);
        ASSERT_TRUE(execute(std::string(test_case.command)));
        execute("stop");
        thread_pool().wait();
        EXPECT_EQ(output.str().find("error:"), std::string::npos) << output.str();

        const auto& limits =
            SearchTestAccess::limits(SearchThreadTestAccess::worker(thread_pool()));
        EXPECT_EQ(limits.depth, test_case.depth);
        EXPECT_EQ(limits.nodes, test_case.nodes);
        EXPECT_EQ(limits.movetime, test_case.movetime);
    }
}

TEST_F(EngineSearchTest, SearchmovesRestrictAndValidateRootMoves) {
    EXPECT_TRUE(execute("go depth 1 searchmoves a2a3 a2a3"));
    thread_pool().wait();
    EXPECT_NE(output.str().find("bestmove a2a3"), std::string::npos) << output.str();

    const std::vector expected_moves{Move(A2, A3)};
    const auto& limits = SearchTestAccess::limits(SearchThreadTestAccess::worker(thread_pool()));
    EXPECT_EQ(limits.root_moves, expected_moves);

    struct InvalidCase {
        const char* command;
        const char* error;
    };

    constexpr InvalidCase invalid_cases[] = {
        {"go searchmoves", "missing searchmoves"},
        {"go searchmoves e2e4 e7e5", "invalid searchmove: e7e5"},
        {"go searchmoves e2e4 depth 3", "invalid searchmove: depth"},
    };

    for (const auto& tc : invalid_cases) {
        SCOPED_TRACE(tc.command);
        output.str("");
        output.clear();

        EXPECT_TRUE(execute(tc.command));

        EXPECT_FALSE(thread_pool().is_searching());
        EXPECT_EQ(output.str(), std::format("info string error: {}\n", tc.error));
    }
}

TEST_F(EngineSearchTest, GoWhileSearchInProgressIsRejected) {
    ASSERT_TRUE(execute("go infinite depth 1"));
    ASSERT_TRUE(thread_pool().is_searching());

    EXPECT_TRUE(execute("go searchmoves invalid"));
    EXPECT_TRUE(execute("stop"));
    thread_pool().wait();

    EXPECT_NE(output.str().find("search already in progress"), std::string::npos) << output.str();
    EXPECT_EQ(output.str().find("invalid searchmove"), std::string::npos) << output.str();
}

TEST_F(EngineSearchTest, StateChangingCommandsWhileSearchInProgressAreRejected) {
    ASSERT_TRUE(execute("setoption name Hash value 2"));
    ASSERT_TRUE(execute("go infinite depth 1"));
    ASSERT_TRUE(thread_pool().is_searching());

    EXPECT_TRUE(execute("setoption name Threads value 2"));
    EXPECT_TRUE(execute("setoption name Hash value 4"));
    EXPECT_TRUE(execute("setoption name Clear Hash"));
    EXPECT_TRUE(execute("ucinewgame"));
    EXPECT_TRUE(execute("position startpos moves e2e4"));
    EXPECT_TRUE(execute("move d2d4"));

    EXPECT_EQ(thread_pool().thread_count(), uci::Options::default_threads);
    EXPECT_EQ(options().hash, 2);
    EXPECT_EQ(search::tt.capacity_mb(), 2U);
    EXPECT_EQ(board().to_fen(), board_test::fen::start);
    EXPECT_TRUE(thread_pool().is_searching());

    EXPECT_TRUE(execute("stop"));
    thread_pool().wait();

    const std::string transcript = output.str();
    for (const std::string_view message : {
             "cannot set option while search is in progress",
             "cannot start new game while search is in progress",
             "cannot set position while search is in progress",
             "cannot run console command while search is in progress",
         })
        EXPECT_NE(transcript.find(message), std::string::npos) << transcript;
}

TEST_F(EngineSearchTest, TerminalPositionsReportDepthZeroAndNullBestMove) {
    // Seed an existing bestmove.
    EXPECT_TRUE(execute("position startpos"));
    EXPECT_TRUE(execute("go depth 1"));
    thread_pool().wait();

    constexpr std::string_view terminal_positions[] = {
        "7k/6Q1/6K1/8/8/8/8/8 b - - 0 1",
        board_test::fen::stalemate,
    };

    for (const std::string_view fen : terminal_positions) {
        SCOPED_TRACE(fen);
        output.str("");
        output.clear();

        EXPECT_TRUE(execute(std::format("position fen {}", fen)));
        EXPECT_TRUE(execute("go depth 10"));
        thread_pool().wait();

        const std::string transcript = output.str();
        EXPECT_EQ(count_output_lines_starting_with("info depth 0 "), 1) << transcript;
        EXPECT_EQ(count_output_lines_starting_with("bestmove "), 1) << transcript;
        EXPECT_NE(transcript.find("bestmove 0000"), std::string::npos) << transcript;
    }
}

TEST_F(EngineSearchTest, UciNewGameClearsTTAndSearchHeuristics) {
    ASSERT_TRUE(execute("setoption name Threads value 2"));

    search::tt.advance_generation();
    search::tt.store(
        search::tt.probe(board().tt_key(), 0),
        Move(Square::E2, Square::E4),
        42,
        3,
        search::TTBound::Exact);
    ASSERT_TRUE(search::tt.probe(board().tt_key(), 0).record.has_value());
    ASSERT_EQ(search::tt.current_generation(), std::uint8_t{1});

    const search::OrderingContext context{
        .side = BLACK,
        .previous_key = search::OrderingContext::make_previous_key(WHITE, PAWN, E4)};
    for (size_t index = 0; index < thread_pool().thread_count(); ++index) {
        auto& history =
            SearchTestAccess::history(SearchThreadTestAccess::worker(thread_pool(), index));
        history.update_quiet_refutations(context, Move(G8, F6));
        SearchTestAccess::quiet_history_entry(history, WHITE, E2, E4) = 16;
        SearchTestAccess::capture_history_entry(history, WHITE, KNIGHT, E5, PAWN) = 256;
        SearchTestAccess::continuation_history_entry(history, WHITE, PAWN, E4, KNIGHT, F6) = 16;
    }

    EXPECT_TRUE(execute("ucinewgame"));

    EXPECT_FALSE(search::tt.probe(board().tt_key(), 0).record.has_value());
    EXPECT_EQ(search::tt.current_generation(), std::uint8_t{0});

    for (size_t index = 0; index < thread_pool().thread_count(); ++index) {
        auto& history =
            SearchTestAccess::history(SearchThreadTestAccess::worker(thread_pool(), index));
        EXPECT_EQ(history.context_for(board(), 0).primary_killer, NULL_MOVE);
        EXPECT_EQ(SearchTestAccess::counter_move_entry(history, context), NULL_MOVE);
        EXPECT_EQ(SearchTestAccess::quiet_history_entry(history, WHITE, E2, E4), 0);
        EXPECT_EQ(SearchTestAccess::capture_history_entry(history, WHITE, KNIGHT, E5, PAWN), 0);
        EXPECT_EQ(
            SearchTestAccess::continuation_history_entry(history, WHITE, PAWN, E4, KNIGHT, F6),
            0);
    }
}

TEST_F(EngineSearchTest, PonderSearchWaitsForHitAndPublishesExistingResult) {
    EXPECT_TRUE(execute("ponderhit"));
    EXPECT_TRUE(output.str().empty()) << output.str();

    EXPECT_TRUE(execute("position fen 7R/8/8/8/8/1K6/8/1k6 w - - 0 1"));
    EXPECT_TRUE(execute("go ponder mate 1 depth 10 nodes 0"));
    ASSERT_TRUE(wait_for_reported_depth(1));

    EXPECT_TRUE(thread_pool().is_searching());
    EXPECT_EQ(count_output_lines_starting_with("bestmove "), 0);
    EXPECT_EQ(search::tt.current_generation(), std::uint8_t{1});

    EXPECT_TRUE(execute("ponderhit"));
    thread_pool().wait();

    const std::string transcript = output.str();
    EXPECT_EQ(count_output_lines_starting_with("bestmove "), 1) << transcript;
    EXPECT_EQ(transcript.find("bestmove 0000"), std::string::npos) << transcript;
    EXPECT_EQ(search::tt.current_generation(), std::uint8_t{1});
}

TEST_F(EngineSearchTest, PonderingIgnoresExhaustedClockUntilHit) {
    EXPECT_TRUE(execute("go ponder wtime 0 btime 0 winc 3000 binc 3000"));
    ASSERT_TRUE(wait_for_reported_depth(4));
    EXPECT_TRUE(thread_pool().is_searching());

    EXPECT_TRUE(execute("ponderhit"));
    thread_pool().wait();
    EXPECT_EQ(count_output_lines_starting_with("bestmove "), 1) << output.str();
    EXPECT_EQ(output.str().find("bestmove 0000"), std::string::npos) << output.str();
}

TEST_F(EngineSearchTest, MateLimitStopsAfterQualifyingCompletedDepth) {
    EXPECT_TRUE(execute("position fen 8/8/8/8/8/3K4/4Q3/k7 w - - 0 1"));
    EXPECT_TRUE(execute("go mate 2 depth 5"));
    thread_pool().wait();

    const search::RootLine result =
        SearchTestAccess::accepted_result(SearchThreadTestAccess::worker(thread_pool()));
    EXPECT_EQ(result.depth, 3);
    EXPECT_EQ(count_output_lines_starting_with("bestmove "), 1);
    EXPECT_NE(output.str().find("score mate 2"), std::string::npos) << output.str();
}

TEST_F(EngineSearchTest, IsReadyRespondsWhileSearchIsActive) {
    constexpr int ready_requests = 32;

    ASSERT_TRUE(execute("go infinite depth 1"));
    ASSERT_TRUE(thread_pool().is_searching());

    for (int i = 0; i < ready_requests; ++i)
        EXPECT_TRUE(execute("isready"));

    EXPECT_TRUE(execute("stop"));
    thread_pool().wait();

    const std::string transcript = output.str();
    int ready_lines = 0;
    int bestmove_lines = 0;
    std::istringstream lines{transcript};
    for (std::string line; std::getline(lines, line);) {
        if (line == "readyok")
            ++ready_lines;
        else if (line.starts_with("bestmove "))
            ++bestmove_lines;
#if !LATRUNCULI_SEARCH_STATS
        else if (!line.starts_with("info "))
            ADD_FAILURE() << "interleaved output: " << line;
#endif
    }

    EXPECT_EQ(ready_lines, ready_requests) << transcript;
    EXPECT_EQ(bestmove_lines, 1) << transcript;
}

TEST_F(EngineSearchTest, FiniteLimitsPublishOneNonNullBestMove) {
    for (const auto command : {
             "go movetime 50",
             "go nodes 1000",
             "go wtime 1000 btime 1000",
             "go wtime 1000 btime 1000 winc 100 binc 100",
         }) {
        SCOPED_TRACE(command);
        output.str("");
        ASSERT_TRUE(execute(command));
        thread_pool().wait();
        EXPECT_EQ(count_output_lines_starting_with("bestmove "), 1) << output.str();
        EXPECT_EQ(output.str().find("bestmove 0000"), std::string::npos) << output.str();
    }
}
