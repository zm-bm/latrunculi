#include "support/engine_test_fixture.hpp"

#include <string>

#include "core/move.hpp"
#include "search/tt.hpp"
#include "gtest/gtest.h"

using EngineOptionsTest = EngineTest;

TEST_F(EngineOptionsTest, IdentificationKeepsDefaultsAfterConfigurationChanges) {
    ASSERT_TRUE(execute("uci"));
    const std::string original = output.str();
    ASSERT_TRUE(execute("setoption name Hash value 8"));
    ASSERT_TRUE(execute("setoption name Threads value 2"));
    ASSERT_TRUE(execute("setoption name Ponder value true"));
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
