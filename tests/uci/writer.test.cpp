#include "uci/writer.hpp"

#include <barrier>
#include <format>
#include <sstream>
#include <string>
#include <thread>

#include <gtest/gtest.h>

#include "core/constants.hpp"
#include "search/search_state.hpp"
#include "uci/options.hpp"

namespace {

search::PV pv_for_move(Move move) {
    search::PV pv;
    search::PV child;
    pv.update(move, child);
    return pv;
}

search::PV pv_for_line(Move first, Move second) {
    search::PV child = pv_for_move(second);
    search::PV pv;
    pv.update(first, child);
    return pv;
}

} // namespace

class UciWriterTest : public ::testing::Test {
protected:
    std::ostringstream oss, err;
    uci::Writer writer{oss, err};

    std::string write_search_info(const search::RootLine& line,
                                  NodeCount nodes = 0,
                                  Milliseconds time = Milliseconds{0}) {
        writer.report_progress(line, nodes, time);
        std::string output = oss.str();
        oss.str("");
        oss.clear();
        return output;
    }
};

TEST_F(UciWriterTest, Help) {
    writer.help();
    EXPECT_NE(err.str().find("Available commands"), std::string::npos);
    EXPECT_NE(err.str().find("d / board"), std::string::npos);
}

TEST_F(UciWriterTest, Identify) {
    writer.identify();

    const std::string identity = "id name Latrunculi " + std::string{engine::version} + '\n';
    EXPECT_TRUE(oss.str().starts_with(identity));
    const std::string transcript = oss.str();
    ASSERT_TRUE(transcript.ends_with("uciok\n"));
    EXPECT_EQ(transcript.find("uciok\n"), transcript.size() - 6);
    EXPECT_TRUE(transcript.ends_with(uci::option_declarations() + "uciok\n"));
}

TEST_F(UciWriterTest, Ready) {
    writer.ready();
    EXPECT_EQ(oss.str(), "readyok\n");
}

TEST_F(UciWriterTest, Bestmove) {
    Move move{E2, E4};
    writer.report_best_move(move);
    EXPECT_EQ(oss.str(), "bestmove e2e4\n");
}

TEST_F(UciWriterTest, BestmoveFormatsNullMoveAsUciNullMove) {
    writer.report_best_move(NULL_MOVE);
    EXPECT_EQ(oss.str(), "bestmove 0000\n");
}

TEST_F(UciWriterTest, SearchProgressSerializesScoresAndPv) {
    struct ScoreCase {
        int value;
        std::string expected_score;
    };

    const ScoreCase cases[] = {
        {.value = 208, .expected_score = "score cp 100"},
        {.value = -208, .expected_score = "score cp -100"},
        {.value = 50, .expected_score = "score cp 24"},
        {.value = -50, .expected_score = "score cp -24"},
        {.value = 30000, .expected_score = "score cp 14423"},
        {.value = -30000, .expected_score = "score cp -14423"},
        {.value = scores::mate - 4, .expected_score = "score mate 2"},
        {.value = -(scores::mate - 4), .expected_score = "score mate -2"},
    };

    for (const ScoreCase& test_case : cases) {
        search::RootLine line{
            .root_move = Move{E2, E4},
            .value = test_case.value,
            .depth = 10,
            .completed = true,
            .pv = pv_for_line(Move{E2, E4}, Move{E7, E5}),
        };

        SCOPED_TRACE(test_case.expected_score);
        EXPECT_EQ(write_search_info(line, 1234, Milliseconds{56}),
                  std::format("info depth 10 {} nodes 1234 time 56 nps 22035 pv e2e4 e7e5\n",
                              test_case.expected_score));
    }
}

TEST_F(UciWriterTest, SearchProgressOmitsUnusableRootPv) {
    search::RootLine null_best{
        .root_move = NULL_MOVE,
        .value = scores::draw,
        .depth = 1,
        .completed = true,
    };
    EXPECT_EQ(write_search_info(null_best), "info depth 1 score cp 0 nodes 0 time 0 nps 0\n");

    search::RootLine incomplete{
        .root_move = Move{E2, E4},
        .value = scores::draw,
        .depth = 1,
        .completed = false,
        .pv = pv_for_move(Move{E2, E4}),
    };
    EXPECT_EQ(write_search_info(incomplete), "info depth 1 score cp 0 nodes 0 time 0 nps 0\n");

    search::RootLine depth_zero{
        .root_move = Move{E2, E4},
        .value = scores::draw,
        .depth = 0,
        .completed = true,
        .pv = pv_for_move(Move{E2, E4}),
    };
    EXPECT_EQ(write_search_info(depth_zero), "info depth 0 score cp 0 nodes 0 time 0 nps 0\n");

    search::RootLine empty_pv{
        .root_move = Move{E2, E4},
        .value = scores::draw,
        .depth = 1,
        .completed = true,
    };
    EXPECT_EQ(write_search_info(empty_pv), "info depth 1 score cp 0 nodes 0 time 0 nps 0\n");
}

TEST_F(UciWriterTest, InfoStringSanitizesLineBreaks) {
    writer.info_string("one\ntwo\rthree");

    EXPECT_EQ(oss.str(), "info string one two three\n");
}

TEST_F(UciWriterTest, DiagnosticLineAppendsNewline) {
    writer.diagnostic_line("This is a diagnostic");

    EXPECT_EQ(err.str(), "This is a diagnostic\n");
}

TEST_F(UciWriterTest, DiagnosticTextWritesRawText) {
    writer.diagnostic_text("one\ntwo\n");

    EXPECT_EQ(err.str(), "one\ntwo\n");
}

TEST(UciWriterConcurrencyTest, SerializesSharedOutputAndErrorStream) {
    constexpr int writes_per_thread = 128;

    std::ostringstream output;
    uci::Writer writer{output, output};
    std::barrier start_line{2};

    std::jthread output_thread([&] {
        start_line.arrive_and_wait();
        for (int i = 0; i < writes_per_thread; ++i) {
            writer.info_string("output");
            std::this_thread::yield();
        }
    });

    std::jthread error_thread([&] {
        start_line.arrive_and_wait();
        for (int i = 0; i < writes_per_thread; ++i) {
            writer.diagnostic_line("error");
            std::this_thread::yield();
        }
    });

    output_thread.join();
    error_thread.join();

    int output_lines = 0;
    int error_lines = 0;
    std::istringstream lines{output.str()};
    for (std::string line; std::getline(lines, line);) {
        if (line == "info string output")
            ++output_lines;
        else if (line == "error")
            ++error_lines;
        else
            ADD_FAILURE() << "interleaved output: " << line;
    }

    EXPECT_EQ(output_lines, writes_per_thread);
    EXPECT_EQ(error_lines, writes_per_thread);
}
