#include "board/notation.hpp"

#include <gtest/gtest.h>

#include <format>
#include <string_view>

#include "board/board.hpp"
#include "support/board_fixtures.hpp"
#include "support/board_snapshot.hpp"

namespace {

void expect_notation(std::string_view fen, Move move, std::string_view expected) {
    SCOPED_TRACE(fen);
    const Board board(fen);
    EXPECT_EQ(to_san(board, move), expected);
    EXPECT_EQ(parse_uci_move(board, move.str()), move);
}

} // namespace

TEST(BoardNotationTest, ResolvesUciUnderpromotions) {
    constexpr std::string_view promotion = "7k/P7/8/8/8/8/8/4K3 w - - 0 1";
    const struct {
        std::string_view fen;
        std::string_view text;
        Move expected;
    } cases[] = {
        {promotion, "a7a8r", Move(A7, A8, MOVE_PROM, ROOK)},
        {promotion, "a7a8b", Move(A7, A8, MOVE_PROM, BISHOP)},
        {promotion, "a7a8n", Move(A7, A8, MOVE_PROM, KNIGHT)},
        {board_test::fen::capture_promotion, "a7b8r", Move(A7, B8, MOVE_PROM, ROOK)},
        {board_test::fen::capture_promotion, "a7b8b", Move(A7, B8, MOVE_PROM, BISHOP)},
        {board_test::fen::capture_promotion, "a7b8n", Move(A7, B8, MOVE_PROM, KNIGHT)},
    };

    for (const auto& test_case : cases) {
        SCOPED_TRACE(test_case.text);
        EXPECT_EQ(parse_uci_move(Board(test_case.fen), test_case.text), test_case.expected);
    }
}

TEST(BoardNotationTest, RejectsNonLegalOrNonExactUciText) {
    constexpr struct {
        std::string_view fen;
        std::string_view text;
    } cases[] = {
        {board_test::fen::start, ""},
        {board_test::fen::start, "e2"},
        {board_test::fen::start, "i2e4"},
        {board_test::fen::start, "e2e9"},
        {board_test::fen::start, "e2e5"},
        {board_test::fen::start, "e7e5"},
        {board_test::fen::start, "e2e2"},
        {board_test::fen::start, "E2E4"},
        {board_test::fen::start, "e2E4"},
        {board_test::fen::start, " e2e4"},
        {board_test::fen::start, "e2e4 "},
        {board_test::fen::start, "e2e4\n"},
        {board_test::fen::start, "e2e4junk"},
        {board_test::fen::start, "e2e4q"},
        {board_test::fen::start, "0000"},
        {board_test::fen::start, "none"},
        {board_test::fen::pinned_rook, "e2f2"},
        {board_test::fen::capture_promotion, "a7b8"},
        {board_test::fen::capture_promotion, "a7b8k"},
        {board_test::fen::capture_promotion, "a7b8Q"},
        {board_test::fen::capture_promotion, "a7a8"},
        {board_test::fen::capture_promotion, "a7a8p"},
        {"4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1", "O-O"},
        {"4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1", "e1h1"},
        {board_test::fen::stalemate, "a8a7"},
        {"7k/6Q1/6K1/8/8/8/8/8 b - - 0 1", "h8h7"},
    };

    for (const auto& test_case : cases) {
        SCOPED_TRACE(test_case.fen);
        SCOPED_TRACE(test_case.text);
        const Board board(test_case.fen);
        EXPECT_EQ(parse_uci_move(board, test_case.text), NULL_MOVE);
    }
}

TEST(BoardNotationTest, UciLookupPreservesMoveHistory) {
    Board board;
    const auto root = board_test::snapshot_board(board);
    board.make(Move(E2, E4));
    const auto after_move = board_test::snapshot_board(board);

    EXPECT_EQ(parse_uci_move(board, "e7e5"), Move(E7, E5));
    EXPECT_EQ(parse_uci_move(board, "e2e4"), NULL_MOVE);
    board_test::expect_same_board_snapshot(board, after_move);
    board.unmake();
    board_test::expect_same_board_snapshot(board, root);
}

TEST(BoardNotationTest, FormatsDiagnosticBoard) {
    const Board board(board_test::fen::kings_only);

    EXPECT_EQ(std::format("{}", board),
              R"(   +---+---+---+---+---+---+---+---+
   |   |   |   |   | k |   |   |   | 8
   +---+---+---+---+---+---+---+---+
   |   |   |   |   |   |   |   |   | 7
   +---+---+---+---+---+---+---+---+
   |   |   |   |   |   |   |   |   | 6
   +---+---+---+---+---+---+---+---+
   |   |   |   |   |   |   |   |   | 5
   +---+---+---+---+---+---+---+---+
   |   |   |   |   |   |   |   |   | 4
   +---+---+---+---+---+---+---+---+
   |   |   |   |   |   |   |   |   | 3
   +---+---+---+---+---+---+---+---+
   |   |   |   |   |   |   |   |   | 2
   +---+---+---+---+---+---+---+---+
   |   |   |   |   | K |   |   |   | 1
   +---+---+---+---+---+---+---+---+
     a   b   c   d   e   f   g   h

FEN: 4k3/8/8/8/8/8/8/4K3 w - - 0 1
)");
}

TEST(BoardNotationTest, FormatsOrdinarySanMoves) {
    expect_notation(board_test::fen::start, Move(E2, E4), "e4");
    expect_notation(board_test::fen::start, Move(G1, F3), "Nf3");
}

TEST(BoardNotationTest, DistinguishesCheckFromCheckmate) {
    expect_notation("4k3/8/8/8/8/8/8/R3K3 w - - 0 1", Move(A1, A8), "Ra8+");
    expect_notation("7k/8/5KQ1/8/8/8/8/8 w - - 0 1", Move(G6, G7), "Qg7#");
}

TEST(BoardNotationTest, FormatsSanCastling) {
    expect_notation("5k2/8/8/8/8/8/8/4K2R w K - 0 1", Move(E1, G1, MOVE_CASTLE), "O-O+");
    expect_notation("4k3/8/8/8/8/8/8/R3K3 w Q - 0 1", Move(E1, C1, MOVE_CASTLE), "O-O-O");
    expect_notation("r3k2r/8/8/8/8/8/8/4K3 b kq - 0 1", Move(E8, G8, MOVE_CASTLE), "O-O");
    expect_notation("r3k2r/8/8/8/8/8/8/4K3 b kq - 0 1", Move(E8, C8, MOVE_CASTLE), "O-O-O");
}

TEST(BoardNotationTest, FormatsSanCaptures) {
    expect_notation("4k3/8/8/3p4/4P3/8/8/4K3 w - - 0 1", Move(E4, D5), "exd5");
    expect_notation("n7/7k/8/8/8/8/8/R3K3 w - - 0 1", Move(A1, A8), "Rxa8");
    expect_notation(board_test::fen::legal_en_passant_a3, Move(B4, A3, MOVE_EP), "bxa3");
}

TEST(BoardNotationTest, DisambiguatesSanByFileRankAndSquare) {
    constexpr std::string_view knights = "4k3/8/8/8/8/8/8/1N2KN2 w - - 0 1";
    constexpr std::string_view rooks = "7k/8/8/8/8/R7/8/R3K3 w - - 0 1";

    expect_notation(knights, Move(B1, D2), "Nbd2");
    expect_notation(knights, Move(F1, D2), "Nfd2");
    expect_notation(rooks, Move(A1, A2), "R1a2");
    expect_notation(rooks, Move(A3, A2), "R3a2");
    expect_notation("4k3/8/8/8/8/1N6/8/1N2KN2 w - - 0 1", Move(B1, D2), "Nb1d2");
}

TEST(BoardNotationTest, IgnoresIllegalMoveWhenDisambiguatingSan) {
    expect_notation("4r1k1/8/8/8/8/5N2/4N3/4K3 w - - 0 1", Move(F3, D4), "Nd4");
}

TEST(BoardNotationTest, FormatsSanPromotions) {
    expect_notation("7k/P7/8/8/8/8/8/4K3 w - - 0 1", Move(A7, A8, MOVE_PROM, QUEEN), "a8=Q+");
    expect_notation(board_test::fen::capture_promotion, Move(A7, B8, MOVE_PROM, QUEEN), "axb8=Q+");
}
