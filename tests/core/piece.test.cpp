#include "core/piece.hpp"

#include <gtest/gtest.h>

TEST(PieceTest, EncodesAndDecodesColorAndType) {
    constexpr struct {
        PieceType type;
        Piece white;
        Piece black;
    } cases[] = {
        {PAWN, W_PAWN, B_PAWN},
        {KNIGHT, W_KNIGHT, B_KNIGHT},
        {BISHOP, W_BISHOP, B_BISHOP},
        {ROOK, W_ROOK, B_ROOK},
        {QUEEN, W_QUEEN, B_QUEEN},
        {KING, W_KING, B_KING},
    };
    for (const auto& test : cases) {
        SCOPED_TRACE(test.type);
        EXPECT_EQ(make_piece(WHITE, test.type), test.white);
        EXPECT_EQ(make_piece(BLACK, test.type), test.black);
        EXPECT_EQ(type_of(test.white), test.type);
        EXPECT_EQ(type_of(test.black), test.type);
        EXPECT_EQ(color_of(test.white), WHITE);
        EXPECT_EQ(color_of(test.black), BLACK);
    }
    EXPECT_EQ(type_of(NO_PIECE), NO_PIECETYPE);
    EXPECT_EQ(~WHITE, BLACK);
    EXPECT_EQ(~BLACK, WHITE);
}

TEST(PieceTest, PieceTypeIndexing) {
    EXPECT_EQ(N_PIECETYPES, 7);
    EXPECT_EQ(piece_slots, 6);
    EXPECT_EQ(piece_slot(PAWN), 0);
    EXPECT_EQ(piece_slot(KING), 5);
    EXPECT_FALSE(is_piece_type(NO_PIECETYPE));
    EXPECT_TRUE(is_piece_type(PAWN));
    EXPECT_TRUE(is_piece_type(KING));
}

TEST(PieceTest, PromotionPieceValidation) {
    EXPECT_FALSE(valid_promotion_piece(NO_PIECETYPE));
    EXPECT_FALSE(valid_promotion_piece(PAWN));
    EXPECT_TRUE(valid_promotion_piece(KNIGHT));
    EXPECT_TRUE(valid_promotion_piece(BISHOP));
    EXPECT_TRUE(valid_promotion_piece(ROOK));
    EXPECT_TRUE(valid_promotion_piece(QUEEN));
    EXPECT_FALSE(valid_promotion_piece(KING));
}
