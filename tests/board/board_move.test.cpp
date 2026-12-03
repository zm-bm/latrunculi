#include "board/board.hpp"

#include <gtest/gtest.h>

#include <array>
#include <string_view>
#include <vector>

#include "core/constants.hpp"
#include "movegen/moves.hpp"
#include "support/board_fixtures.hpp"
#include "support/board_snapshot.hpp"

namespace {

PositionKey observed_child_tt_key = 0;
int tt_key_ready_calls = 0;

void observe_child_tt_key(PositionKey tt_key) noexcept {
    observed_child_tt_key = tt_key;
    ++tt_key_ready_calls;
}

void expect_move_round_trip(std::string_view before, Move move, std::string_view after) {
    Board board(before);
    const auto before_snapshot = board_test::snapshot_board(board);

    board.make(move);
    EXPECT_EQ(board.to_fen(), after);
    EXPECT_EQ(board.key(), board.recompute_key());
    board_test::expect_base_terms_consistent(board);

    board.unmake();
    board_test::expect_same_board_snapshot(board, before_snapshot);
}

} // namespace

TEST(BoardMoveTest, MakesAndUnmakesOrdinaryMovesInLifoOrder) {
    Board board(board_test::fen::start);
    const auto root = board_test::snapshot_board(board);
    EXPECT_FALSE(board.can_unmake());
    EXPECT_TRUE(board.previous_move().is_null());

    const Move first(G1, F3);
    board.make(first);
    EXPECT_EQ(board.to_fen(), "rnbqkbnr/pppppppp/8/8/8/5N2/PPPPPPPP/RNBQKB1R b KQkq - 1 1");
    EXPECT_EQ(board.key(), board.recompute_key());
    board_test::expect_base_terms_consistent(board);
    EXPECT_TRUE(board.can_unmake());
    EXPECT_EQ(board.previous_move(), first);
    const auto after_first = board_test::snapshot_board(board);

    const Move second(G8, F6);
    board.make(second);
    EXPECT_EQ(board.previous_move(), second);
    EXPECT_EQ(board.key(), board.recompute_key());
    board_test::expect_base_terms_consistent(board);

    board.unmake();
    board_test::expect_same_board_snapshot(board, after_first);

    board.unmake();
    board_test::expect_same_board_snapshot(board, root);
}

TEST(BoardMoveTest, MakesAndUnmakesCapture) {
    expect_move_round_trip(board_test::fen::perft_position_2,
                           Move(E2, A6),
                           "r3k2r/p1ppqpb1/Bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPB1PPP/R3K2R b KQkq - 0 1");
}

TEST(BoardMoveTest, SaturatesHalfmoveClockAndRestoresItOnUnmake) {
    Board board("7k/8/8/8/8/8/R7/K7 b - - 254 1");
    const auto root = board_test::snapshot_board(board);

    board.make(Move(H8, G8));
    EXPECT_EQ(board.halfmove_clock(), 255);
    const auto at_limit = board_test::snapshot_board(board);

    board.make(Move(A1, B1));
    EXPECT_EQ(board.halfmove_clock(), 255);
    EXPECT_TRUE(board.is_draw());
    EXPECT_EQ(board.tt_key(), Board(board.to_fen()).tt_key());
    board_test::expect_base_terms_consistent(board);

    board.unmake();
    board_test::expect_same_board_snapshot(board, at_limit);

    board.make_null();
    EXPECT_EQ(board.halfmove_clock(), 255);
    EXPECT_EQ(board.fullmove_number(), 2);
    EXPECT_TRUE(board.is_draw());
    board.unmake_null();
    board_test::expect_same_board_snapshot(board, at_limit);

    board.unmake();
    board_test::expect_same_board_snapshot(board, root);
}

TEST(BoardMoveTest, ResetsSaturatedHalfmoveClockOnPawnMovesAndCaptures) {
    expect_move_round_trip("7k/8/8/8/8/8/P7/K7 w - - 255 1",
                           Move(A2, A3),
                           "7k/8/8/8/8/P7/8/K7 b - - 0 1");
    expect_move_round_trip("7k/8/8/8/r7/8/R7/K7 w - - 255 1",
                           Move(A2, A4),
                           "7k/8/8/8/R7/8/8/K7 b - - 0 1");
}

TEST(BoardMoveTest, AdvancesLargeFullmoveNumbersAndRestoresThemOnUnmake) {
    expect_move_round_trip("7k/8/8/8/8/8/8/K7 b - - 255 1073741824",
                           Move(H8, G8),
                           "6k1/8/8/8/8/8/8/K7 w - - 255 1073741825");
    expect_move_round_trip("7k/8/8/8/8/8/8/K7 b - - 0 2147483647",
                           Move(H8, G8),
                           "6k1/8/8/8/8/8/8/K7 w - - 1 2147483648");
}

TEST(BoardMoveTest, UpdatesCastlingRights) {
    struct Case {
        std::string_view before;
        Move move;
        std::string_view after;
    };

    constexpr std::array cases = {
        Case{"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 1 1",
             Move(A1, A8),
             "R3k2r/8/8/8/8/8/8/4K2R b Kk - 0 1"},
        Case{board_test::fen::perft_position_2,
             Move(E1, D1),
             "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R2K3R b kq - 1 1"},
        Case{board_test::fen::perft_position_2,
             Move(H1, F1),
             "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3KR2 b Qkq - 1 1"},
        Case{board_test::fen::perft_position_2,
             Move(A1, C1),
             "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/2R1K2R b Kkq - 1 1"},
    };

    for (const auto& test : cases) {
        SCOPED_TRACE(testing::Message() << test.before << " move=" << test.move);
        expect_move_round_trip(test.before, test.move, test.after);
    }
}

TEST(BoardMoveTest, DoublePushUpdatesEnPassantState) {
    struct Case {
        std::string_view before;
        Move move;
        std::string_view after;
        Square enpassant_target;
        Square legal_enpassant_target;
    };

    constexpr std::array cases = {
        Case{"4k3/3p4/8/4P3/8/8/8/4K3 b - - 0 1",
             Move(D7, D5),
             "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 2",
             D6,
             D6},
        Case{board_test::fen::white_pawn_e2,
             Move(E2, E4),
             "4k3/8/8/8/4P3/8/8/4K3 b - e3 0 1",
             E3,
             INVALID},
    };

    for (const auto& test : cases) {
        SCOPED_TRACE(test.before);
        Board board(test.before);
        const auto before = board_test::snapshot_board(board);

        board.make(test.move);
        EXPECT_EQ(board.enpassant_target(), test.enpassant_target);
        EXPECT_EQ(board.legal_enpassant_target(), test.legal_enpassant_target);
        EXPECT_EQ(board.to_fen(), test.after);
        EXPECT_EQ(board.key(), board.recompute_key());
        board_test::expect_base_terms_consistent(board);

        board.unmake();
        board_test::expect_same_board_snapshot(board, before);
    }
}

TEST(BoardMoveTest, MakesAndUnmakesEnPassantCapture) {
    Board board(board_test::fen::legal_en_passant_a3);
    const auto before = board_test::snapshot_board(board);

    board.make(Move(B4, A3, MOVE_EP));
    EXPECT_EQ(board.to_fen(), "4k3/8/8/8/8/p7/8/4K3 w - - 0 2");
    EXPECT_EQ(board.legal_enpassant_target(), INVALID);
    EXPECT_EQ(board.key(), board.recompute_key());
    board_test::expect_base_terms_consistent(board);

    board.unmake();
    board_test::expect_same_board_snapshot(board, before);
}

TEST(BoardMoveTest, MakesAndUnmakesCastling) {
    struct Case {
        Move move;
        std::string_view after;
    };

    constexpr std::array cases = {
        Case{Move(E1, G1, MOVE_CASTLE),
             "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R4RK1 b kq - 1 1"},
        Case{Move(E1, C1, MOVE_CASTLE),
             "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/2KR3R b kq - 1 1"},
    };

    for (const auto& test : cases) {
        SCOPED_TRACE(test.move);
        expect_move_round_trip(board_test::fen::perft_position_2, test.move, test.after);
    }
}

TEST(BoardMoveTest, MakesAndUnmakesPromotions) {
    struct Case {
        std::string_view before;
        Move move;
        std::string_view after;
    };

    constexpr std::array cases = {
        Case{board_test::fen::white_pawn_on_a7,
             Move(A7, A8, MOVE_PROM, QUEEN),
             "Q3k3/8/8/8/8/8/8/4K3 b - - 0 1"},
        Case{board_test::fen::white_pawn_on_a7,
             Move(A7, A8, MOVE_PROM, BISHOP),
             "B3k3/8/8/8/8/8/8/4K3 b - - 0 1"},
        Case{board_test::fen::capture_promotion,
             Move(A7, B8, MOVE_PROM, QUEEN),
             "1Q2k3/8/8/8/8/8/8/4K3 b - - 0 1"},
    };

    for (const auto& test : cases) {
        SCOPED_TRACE(testing::Message() << test.before << " move=" << test.move);
        expect_move_round_trip(test.before, test.move, test.after);
    }
}

TEST(BoardMoveTest, MakesAndUnmakesNullMove) {
    constexpr std::string_view fens[] = {
        board_test::fen::start,
        board_test::fen::perft_position_2,
        board_test::fen::legal_en_passant_a3,
        board_test::fen::unhashable_en_passant_e3};

    for (const std::string_view fen : fens) {
        SCOPED_TRACE(fen);
        Board board(fen);
        const auto before = board_test::snapshot_board(board);
        const auto side_to_move = board.side_to_move();
        const auto halfmove_clock = board.halfmove_clock();
        const auto fullmove_number = board.fullmove_number();

        board.make_null();

        EXPECT_EQ(board.occupancy(), before.occupancy);
        EXPECT_EQ(board.base_terms(), before.base_terms);
        board_test::expect_base_terms_consistent(board);
        EXPECT_EQ(board.side_to_move(), ~side_to_move);
        EXPECT_EQ(+board.halfmove_clock(), +halfmove_clock + 1);
        EXPECT_EQ(board.fullmove_number(), fullmove_number);
        EXPECT_EQ(board.enpassant_target(), INVALID);
        EXPECT_EQ(board.legal_enpassant_target(), INVALID);
        EXPECT_TRUE(board.previous_move().is_null());
        EXPECT_TRUE(board.can_unmake());
        EXPECT_EQ(board.key(), board.recompute_key());

        board.unmake_null();
        board_test::expect_same_board_snapshot(board, before);
    }
}

TEST(BoardMoveTest, TraversesAndUnwindsBeyondTheSearchDepthReserve) {
    constexpr std::array cycle = {
        Move(A1, B1),
        Move(H8, G8),
        Move(B1, A1),
        Move(G8, H8),
    };
    constexpr int traversal_plies = engine::max_search_ply + 8;

    Board board(board_test::fen::corner_cycle);
    std::vector<board_test::BoardSnapshot> positions;
    positions.reserve(traversal_plies);

    for (int ply = 0; ply < traversal_plies; ++ply) {
        positions.push_back(board_test::snapshot_board(board));
        board.make(cycle[ply % cycle.size()]);
    }

    ASSERT_TRUE(board.can_unmake());
    for (auto position = positions.rbegin(); position != positions.rend(); ++position) {
        board.unmake();
        board_test::expect_same_board_snapshot(board, *position);
    }
    EXPECT_FALSE(board.can_unmake());
}

TEST(BoardMoveTest, TTKeyReadyCallbackMatchesCompletedPositionAcrossMoveTypes) {
    constexpr std::string_view fens[] = {
        "7k/8/8/8/8/8/6Q1/6K1 w - - 98 1",
        "7k/8/8/8/8/8/6Q1/6K1 w - - 15 1",
        "7k/8/8/8/8/8/6Q1/6K1 w - - 79 1",
        "7k/8/8/8/8/7p/6QP/6K1 w - - 80 1",
        board_test::fen::start,
        board_test::fen::perft_position_2,
        board_test::fen::castling,
        board_test::fen::promotion_options,
        board_test::fen::capture_promotion,
        board_test::fen::legal_en_passant_a3,
        board_test::fen::pinned_en_passant_e3,
        // After d7-d5, e5xd6 is legal en passant.
        "4k3/3p4/8/4P3/8/8/8/4K3 b - - 0 1",
        // After c7-c5, b5xc6 would expose the king to the rook on h5.
        "8/2p1p3/3p4/KP5r/1R3p1k/8/6P1/8 b - - 0 1",
    };

    for (const auto fen : fens) {
        Board board(fen);
        const auto before = board_test::snapshot_board(board);

        movegen::UnscoredMoves moves(board);
        for (Move move = moves.next(); !move.is_null(); move = moves.next()) {

            SCOPED_TRACE(testing::Message() << fen << " move=" << move);

            Board reference(board);
            reference.make(move);

            tt_key_ready_calls = 0;
            board.make(move, observe_child_tt_key);

            EXPECT_EQ(tt_key_ready_calls, 1);
            EXPECT_EQ(observed_child_tt_key, board.tt_key());
            EXPECT_EQ(observed_child_tt_key, Board(board.to_fen()).tt_key());
            board_test::expect_same_board_snapshot(board, board_test::snapshot_board(reference));

            board.unmake();
            board_test::expect_same_board_snapshot(board, before);
        }
    }
}

TEST(BoardMoveTest, NullTTKeyReadyCallbackMatchesCompletedPosition) {
    constexpr std::string_view fens[] = {
        "7k/8/8/8/8/8/6Q1/6K1 w - - 98 1",
        "7k/8/8/8/8/8/6Q1/6K1 w - - 15 1",
        "7k/8/8/8/8/8/6Q1/6K1 w - - 79 1",
        "7k/8/8/8/8/7p/6QP/6K1 w - - 80 1",
        board_test::fen::start,
        board_test::fen::perft_position_2,
        board_test::fen::legal_en_passant_a3,
        board_test::fen::unhashable_en_passant_e3,
    };

    for (const auto fen : fens) {
        SCOPED_TRACE(fen);

        Board board(fen);
        Board reference(board);
        const auto before = board_test::snapshot_board(board);
        reference.make_null();

        tt_key_ready_calls = 0;
        board.make_null(observe_child_tt_key);

        EXPECT_EQ(tt_key_ready_calls, 1);
        EXPECT_EQ(observed_child_tt_key, board.tt_key());
        EXPECT_EQ(observed_child_tt_key, Board(board.to_fen()).tt_key());
        board_test::expect_same_board_snapshot(board, board_test::snapshot_board(reference));

        board.unmake_null();
        board_test::expect_same_board_snapshot(board, before);
    }
}
