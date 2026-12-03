#include <limits>

#include <gtest/gtest.h>

#include "search/limits.hpp"

namespace search {

TEST(SearchLimitsTest, NormalizationPreservesValidRequests) {
    Limits limits;

    limits.depth = 10;
    limits.movetime = Milliseconds{2000};
    limits.nodes = 10000;
    limits.wtime = Milliseconds{3000};
    limits.btime = Milliseconds{4000};
    limits.winc = Milliseconds{12};
    limits.binc = Milliseconds{13};
    limits.movestogo = 5;
    limits.mate = 2;
    limits.infinite = true;
    limits.ponder = true;
    limits.root_moves = {Move(E2, E4), Move(D2, D4), Move(E2, E4)};
    limits.normalize();

    EXPECT_EQ(limits.depth, 10);
    EXPECT_EQ(limits.movetime, Milliseconds{2000});
    EXPECT_EQ(limits.nodes, 10000U);
    EXPECT_EQ(limits.wtime, Milliseconds{3000});
    EXPECT_EQ(limits.btime, Milliseconds{4000});
    EXPECT_EQ(limits.winc, Milliseconds{12});
    EXPECT_EQ(limits.binc, Milliseconds{13});
    EXPECT_EQ(limits.movestogo, 5);
    EXPECT_EQ(limits.mate, 2);
    EXPECT_TRUE(limits.infinite);
    EXPECT_TRUE(limits.ponder);
    EXPECT_EQ(limits.root_moves, (std::vector{Move(E2, E4), Move(D2, D4), Move(E2, E4)}));
}

TEST(SearchLimitsTest, NormalizationPreservesWideLimits) {
    using Rep = Milliseconds::rep;

    constexpr NodeCount max_nodes = std::numeric_limits<NodeCount>::max();
    constexpr Rep max_time = std::numeric_limits<Rep>::max();
    Limits limits;

    limits.movetime = Milliseconds{max_time};
    limits.nodes = max_nodes;
    limits.wtime = limits.btime = limits.winc = limits.binc = Milliseconds{max_time};
    limits.movestogo = limits.mate = std::numeric_limits<int>::max();
    limits.normalize();

    EXPECT_EQ(limits.movetime, Milliseconds{max_time});
    EXPECT_EQ(limits.nodes, max_nodes);
    EXPECT_EQ(limits.wtime, Milliseconds{max_time});
    EXPECT_EQ(limits.btime, Milliseconds{max_time});
    EXPECT_EQ(limits.winc, Milliseconds{max_time});
    EXPECT_EQ(limits.binc, Milliseconds{max_time});
    EXPECT_EQ(limits.movestogo, std::numeric_limits<int>::max());
    EXPECT_EQ(limits.mate, std::numeric_limits<int>::max());
}

TEST(SearchLimitsTest, NormalizationClampsOutOfRangeValues) {
    Limits limits;

    limits.movetime = Milliseconds{-50};
    limits.wtime = Milliseconds{-1};
    limits.btime = Milliseconds{-1};
    limits.winc = Milliseconds{-1};
    limits.binc = Milliseconds{-1};
    limits.movestogo = 0;
    limits.mate = 0;
    limits.nodes = 0;

    limits.normalize();
    // A second normalization must leave the normalized request unchanged.
    for (int pass = 0; pass < 2; ++pass) {
        SCOPED_TRACE(pass);
        EXPECT_EQ(limits.movetime, Milliseconds{1});
        EXPECT_EQ(limits.wtime, Milliseconds{0});
        EXPECT_EQ(limits.btime, Milliseconds{0});
        EXPECT_EQ(limits.winc, Milliseconds{0});
        EXPECT_EQ(limits.binc, Milliseconds{0});
        EXPECT_EQ(limits.movestogo, 1);
        EXPECT_EQ(limits.mate, 1);
        EXPECT_EQ(limits.nodes, 0U);
        limits.normalize();
    }

    for (int depth :
         {std::numeric_limits<int>::min(),
          0,
          1,
          Limits::max_depth,
          std::numeric_limits<int>::max()}) {
        SCOPED_TRACE(depth);
        limits.depth = depth;
        const int expected = depth <= 1 ? 1 : Limits::max_depth;
        limits.normalize();
        EXPECT_EQ(limits.depth, expected);
        limits.normalize();
        EXPECT_EQ(limits.depth, expected);
    }
}

TEST(SearchLimitsTest, DefaultsLeaveOptionalLimitsUnset) {
    Limits limits;
    limits.normalize();

    EXPECT_EQ(limits.depth, Limits::max_depth);
    EXPECT_FALSE(limits.movetime.has_value());
    EXPECT_FALSE(limits.nodes.has_value());
    EXPECT_FALSE(limits.wtime.has_value());
    EXPECT_FALSE(limits.btime.has_value());
    EXPECT_FALSE(limits.winc.has_value());
    EXPECT_FALSE(limits.binc.has_value());
    EXPECT_FALSE(limits.movestogo.has_value());
    EXPECT_FALSE(limits.mate.has_value());
}

TEST(SearchLimitsTest, MateLimitUsesUciMoveDistanceForEitherSide) {
    Limits limits;
    limits.mate = 2;

    EXPECT_TRUE(limits.has_mate_within_limit(scores::mate - 3));
    EXPECT_TRUE(limits.has_mate_within_limit(-scores::mate + 4));
    EXPECT_FALSE(limits.has_mate_within_limit(scores::mate - 5));
    EXPECT_FALSE(limits.has_mate_within_limit(200));

    limits.mate.reset();
    EXPECT_FALSE(limits.has_mate_within_limit(scores::mate - 1));
}

} // namespace search
