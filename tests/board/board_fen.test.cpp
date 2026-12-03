#include <gtest/gtest.h>

#include <array>
#include <stdexcept>
#include <string_view>

#include "board/board.hpp"
#include "core/constants.hpp"
#include "support/board_fixtures.hpp"
#include "support/board_snapshot.hpp"

namespace {

constexpr std::array<std::string_view, 7> round_trip_fens = {
    board_test::fen::start,
    board_test::fen::perft_position_2,
    board_test::fen::perft_position_4_black,
    board_test::fen::legal_en_passant_a3,
    board_test::fen::unhashable_en_passant_e3,
    board_test::fen::en_passant_d6_with_clocks,
    board_test::fen::max_halfmove_long_fullmove,
};

} // namespace

TEST(BoardFenTest, RoundTripsRepresentativePositions) {
    for (const std::string_view fen : round_trip_fens) {
        SCOPED_TRACE(fen);
        Board board(fen);
        EXPECT_EQ(board.to_fen(), fen);

        Board reloaded(board.to_fen());
        board_test::expect_same_board_snapshot(reloaded, board_test::snapshot_board(board));
        EXPECT_EQ(reloaded.key(), reloaded.recompute_key());
    }
}

TEST(BoardFenTest, FourFieldFenNormalizesClocks) {
    EXPECT_EQ(Board("4k3/8/8/8/8/8/8/4K3 w - -").to_fen(), board_test::fen::kings_only);
    EXPECT_EQ(Board("4k3/8/8/8/8/8/8/4K3 b - -").to_fen(), "4k3/8/8/8/8/8/8/4K3 b - - 0 1");
}

TEST(BoardFenTest, LoadingFenReplacesTraversalAndRepetitionHistory) {
    Board board(board_test::fen::repetition_cycle);
    board_test::complete_repetition_cycle(board);
    board_test::complete_repetition_cycle(board);
    board.make(Move(E6, F5));
    ASSERT_TRUE(board.can_unmake());
    ASSERT_TRUE(board.is_draw());

    const Board expected(board_test::fen::start);
    board.load_fen(board_test::fen::start);

    EXPECT_FALSE(board.can_unmake());
    EXPECT_TRUE(board.previous_move().is_null());
    EXPECT_FALSE(board.is_draw());
    board_test::expect_same_board_snapshot(board, board_test::snapshot_board(expected));
}

TEST(BoardFenTest, InvalidFenLeavesBoardAndTraversalUnchanged) {
    constexpr std::string_view invalid_fens[] = {
        "invalid fen string",
        "4k3/8/8/8/8/8/8/4K3 w - - 0",
        "4k3/8/8/8/8/8/8/4K3 w - - 0 1 extra",
        "4k3/8/8/8/8/8/4K3 w - - 0 1",
        "9/8/8/8/8/8/8/4K2k w - - 0 1",
        "7/8/8/8/8/8/8/4K2k w - - 0 1",
        "4k03/8/8/8/8/8/8/4K3 w - - 0 1",
        "4k3/8/8/8/8/8/8/4K2X w - - 0 1",
        "8/8/8/8/8/8/8/4K3 w - - 0 1",
        "4k3/8/8/8/8/8/8/4K2K w - - 0 1",
        "P3k3/8/8/8/8/8/8/4K3 w - - 0 1",
        "4k3/8/8/8/8/8/8/4K3 x - - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w QK - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w KZ - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w KK - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w K - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w Q - 0 1",
        "4k3/8/8/8/8/8/8/4K3 b k - 0 1",
        "4k3/8/8/8/8/8/8/4K3 b q - 0 1",
        "4k3/8/8/8/8/8/8/3K3R w K - 0 1",
        "r2k4/8/8/8/8/8/8/4K3 b q - 0 1",
        "4k3/8/8/8/8/8/8/4K2N w K - 0 1",
        "4k3/8/8/8/8/8/8/r3K3 w Q - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w - e3 0 1",
        "4k3/8/8/8/8/8/8/4K3 b - e6 0 1",
        "4k3/8/8/8/8/8/8/4K3 w - e9 0 1",
        "4k3/8/8/8/8/8/8/4K3 w - - -1 1",
        "4k3/8/8/8/8/8/8/4K3 w - - 12x 1",
        "4k3/8/8/8/8/8/8/4K3 w - - 256 1",
        "4k3/8/8/8/8/8/8/4K3 w - - 0 0",
        "4k3/8/8/8/8/8/8/4K3 w - - 0 4294967296",
        "3q1k1Q/q2Q2q1/1QNQnQ2/1nQqqN2/qqqqQQqq/1nQQQn2/1QNqNQ2/qK1Q2q1 w - - 0 1",
    };

    Board board(board_test::fen::repetition_cycle);
    board_test::complete_repetition_cycle(board);
    board_test::complete_repetition_cycle(board);
    board.make(Move(E6, F5));
    ASSERT_TRUE(board.is_draw());
    const auto before = board_test::snapshot_board(board);
    Board expected(board);

    for (const auto fen : invalid_fens) {
        SCOPED_TRACE(fen);
        EXPECT_THROW((void)Board{fen}, std::invalid_argument);
        EXPECT_THROW(board.load_fen(fen), std::invalid_argument);
        board_test::expect_same_board_snapshot(board, before);
        EXPECT_TRUE(board.is_draw());
    }

    while (expected.can_unmake()) {
        ASSERT_TRUE(board.can_unmake());
        board.unmake();
        expected.unmake();
        board_test::expect_same_board_snapshot(board, board_test::snapshot_board(expected));
        EXPECT_EQ(board.is_draw(), expected.is_draw());
    }
}

TEST(BoardFenTest, LoadingFenAfterLongHistoryStartsAFreshUsableRoot) {
    Board board;
    for (int ply = 0; ply < engine::max_search_ply + 8; ++ply)
        board.make_null();
    ASSERT_TRUE(board.can_unmake());

    board.load_fen(board_test::fen::start);
    const auto root = board_test::snapshot_board(board);
    EXPECT_FALSE(board.can_unmake());

    board.make(Move(E2, E4));
    board.unmake();

    EXPECT_FALSE(board.can_unmake());
    board_test::expect_same_board_snapshot(board, root);
}
