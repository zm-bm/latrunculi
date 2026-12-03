#include "support/engine_test_fixture.hpp"

#include <atomic>
#include <chrono>
#include <format>
#include <sstream>
#include <string>
#include <thread>
#include <utility>

#include "support/board_fixtures.hpp"
#include "gtest/gtest.h"

TEST(CapturedOutputTest, CapturesWritesAndResetsWhileIdle) {
    CapturedOutput output;
    output.write("ready", 5);
    output.put('\n');
    output.flush();

    ASSERT_TRUE(output.good());
    const auto snapshot = output.str();
    EXPECT_EQ(snapshot, "ready\n");

    output.str("next");
    output.put('!');
    EXPECT_EQ(output.str(), "next!");
    EXPECT_EQ(snapshot, "ready\n");

    output.str("");
    output.clear();
    EXPECT_TRUE(output.str().empty());
    output << "readyok\n";
    EXPECT_EQ(output.str(), "readyok\n");
}

TEST(CapturedOutputTest, SnapshotsDuringWritesPreserveTranscript) {
    CapturedOutput output;
    constexpr int lines = 1000;
    constexpr std::string_view line = "info depth 1\n";
    std::string expected;
    for (int index = 0; index < lines; ++index)
        expected += line;

    std::atomic<bool> finished{false};
    std::jthread writer([&] {
        for (int index = 0; index < lines; ++index) {
            output << "info depth 1";
            output.put('\n');
        }
        finished.store(true);
    });

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do {
        EXPECT_TRUE(expected.starts_with(output.str()));
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (!finished.load() && std::chrono::steady_clock::now() < deadline);

    const bool completed = finished.load();
    writer.join();
    EXPECT_TRUE(completed);
    EXPECT_TRUE(output.good());
    EXPECT_EQ(output.str(), expected);
}

TEST(EngineLoopTest, ReadsConfiguredInputStream) {
    std::istringstream input{"isready\nquit\n"};
    std::ostringstream output;
    uci::Engine engine{output, output, input};

    engine.loop();

    EXPECT_NE(output.str().find("readyok"), std::string::npos);
}

TEST(EngineLoopTest, QuitAndEofAllowDestructionDuringSearch) {
    for (const std::string mode : {"", "infinite", "ponder"}) {
        for (const std::string ending : {"quit\n", "exit\n", ""}) {
            SCOPED_TRACE(mode + " / " + ending);
            std::istringstream input{
                "setoption name Threads value 3\nposition startpos\ngo " + mode + '\n' + ending};
            CapturedOutput output;
            {
                uci::Engine engine{output, output, input};
                engine.loop();
            }
            const std::string transcript = output.str();
            const auto bestmove = transcript.find("bestmove ");
            ASSERT_NE(bestmove, std::string::npos) << transcript;
            EXPECT_EQ(transcript.find("bestmove ", bestmove + 1), std::string::npos);
            EXPECT_EQ(transcript.find("bestmove 0000"), std::string::npos);
        }
    }
}

TEST_F(EngineTest, UnknownPrefixesRecoverWithoutRedispatchingPayload) {
    EXPECT_TRUE(execute("noise ignored isready"));
    EXPECT_EQ(output.str(), "readyok\n");

    for (const auto command :
         {"debug joho isready",
          "noise setoption name Debug value isready",
          "position invalid quit"}) {
        SCOPED_TRACE(command);
        output.str("");
        EXPECT_TRUE(execute(command));
        EXPECT_NE(output.str().find("error:"), std::string::npos);
        EXPECT_EQ(output.str().find("readyok"), std::string::npos);
    }
    for (const auto command : {"", " \t ", "notacommand arg", "register quit"}) {
        SCOPED_TRACE(command);
        output.str("");
        EXPECT_TRUE(execute(command));
        EXPECT_TRUE(output.str().empty());
    }
}

TEST_F(EngineTest, BoardDisplayAliasMatchesBoardCommand) {
    EXPECT_TRUE(execute("board"));
    const auto expected = output.str();
    ASSERT_FALSE(expected.empty());
    output.str("");
    EXPECT_TRUE(execute("d"));
    EXPECT_EQ(output.str(), expected);
}

TEST_F(EngineTest, QuitAndExitEndTheCommandLoop) {
    EXPECT_FALSE(execute("quit"));
    EXPECT_FALSE(execute("exit"));
}

TEST_F(EngineTest, RegisterCommandIsSilentNoop) {
    EXPECT_TRUE(execute("register later"));

    EXPECT_TRUE(output.str().empty()) << output.str();
}

TEST_F(EngineTest, UnknownInputIsIgnoredAndRecoveredDebugControlsDiagnostics) {
    EXPECT_TRUE(execute("invalidcommand"));
    EXPECT_TRUE(output.str().empty()) << output.str();

    EXPECT_TRUE(execute("joho debug on"));
    EXPECT_EQ(output.str(), "info string debug mode enabled\n");

    output.str("");
    output.clear();
    EXPECT_TRUE(execute("position startpos moves e2e4"));
    EXPECT_EQ(output.str(),
              std::format("info string debug position {}\n", board_test::fen::after_e2e4));

    output.str("");
    output.clear();
    EXPECT_TRUE(execute("debug off"));
    EXPECT_EQ(output.str(), "info string debug mode disabled\n");

    output.str("");
    output.clear();
    EXPECT_TRUE(execute("position startpos"));
    EXPECT_TRUE(output.str().empty()) << output.str();
}

TEST_F(EngineTest, IdentifiesItselfAndReportsReadiness) {
    EXPECT_TRUE(execute("uci"));
    EXPECT_NE(output.str().find("id name Latrunculi"), std::string::npos);
    EXPECT_NE(output.str().find("uciok\n"), std::string::npos);

    output.str("");
    EXPECT_TRUE(execute("isready"));
    EXPECT_EQ(output.str(), "readyok\n");
}

TEST_F(EngineTest, PerftCommandReportsNodesWithoutChangingPosition) {
    for (const auto& [command, expected] : {
             std::pair{"perft 0", "NODES: 1"},
             std::pair{"perft 1", "NODES: 20"},
         }) {
        SCOPED_TRACE(command);
        output.str("");
        EXPECT_TRUE(execute(command));
        EXPECT_NE(output.str().find(expected), std::string::npos);
        EXPECT_EQ(board().to_fen(), board_test::fen::start);
    }
}
