#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

#include "board/board.hpp"
#include "board/notation.hpp"
#include "eval/evaluation.hpp"
#include "eval/kernels.hpp"
#include "eval/network.hpp"
#include "movegen/moves.hpp"
#include "support/board_snapshot.hpp"

namespace {

void expect_update_matches(const Board& before, const Board& after) {
    // Derive changes from board differences, independently of move decoding.
    eval::PieceChanges changes;
    for (Square square = A1; square != INVALID; ++square) {
        const Piece old_piece = before.piece_on(square);
        const Piece new_piece = after.piece_on(square);
        if (old_piece == new_piece)
            continue;
        if (old_piece != NO_PIECE && type_of(old_piece) != KING)
            changes.remove(old_piece, square);
        if (new_piece != NO_PIECE && type_of(new_piece) != KING)
            changes.add(new_piece, square);
    }
    for (Color color : {BLACK, WHITE}) {
        if (before.king_sq(color) != after.king_sq(color))
            changes.moved_king = color;
    }

    auto previous = before.neural_state();
    eval::Accumulators scalar;
    for (auto& values : scalar.values)
        values.fill(std::numeric_limits<std::int16_t>::min());
    eval::update<eval::Backend::Scalar>(after, previous, scalar, changes);
    EXPECT_EQ(scalar, eval::refresh<eval::Backend::Scalar>(after));
    EXPECT_EQ(scalar, after.neural_state());
    EXPECT_EQ(previous, before.neural_state());
#if defined(__AVX2__)
    eval::Accumulators avx;
    for (auto& values : avx.values)
        values.fill(std::numeric_limits<std::int16_t>::max());
    eval::update<eval::Backend::Avx2>(after, previous, avx, changes);
    EXPECT_EQ(avx, scalar);
    EXPECT_EQ(previous, before.neural_state());
#endif
}

} // namespace

TEST(HalfKpTest, LegacyFeatureCoordinatesAndColorEncoding) {
    EXPECT_EQ(eval::feature(WHITE, E1, WHITE, PAWN, A2), 2573);
    EXPECT_EQ(eval::feature(BLACK, E8, BLACK, PAWN, A7), 1939);
    EXPECT_EQ(eval::feature(WHITE, E1, BLACK, PAWN, A7), 2677);
}

TEST(HalfKpTest, AdapterUsesSignedTruncationAndStaysOutsideMateBand) {
    EXPECT_EQ(eval::adapt(0), 28);
    EXPECT_EQ(eval::adapt(-1), 27);
    EXPECT_EQ(eval::adapt(-23), 0);
    EXPECT_EQ(eval::adapt(-24), -2);
    EXPECT_EQ(eval::adapt(24), 58);
    EXPECT_EQ(eval::adapt(std::numeric_limits<int>::max()), 30000);
    EXPECT_EQ(eval::adapt(std::numeric_limits<int>::min()), -30000);
    EXPECT_LT(eval::static_limit, scores::tt_mate_bound);
}

TEST(HalfKpTest, SpecialMoveUpdatesMatchScalarAndRestoreState) {
    for (const char* fen :
         {Board::start_fen,
          "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1",
          "r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1",
          "4k3/8/8/8/8/8/3r4/4K3 w - - 0 1",
          "4k3/3R4/8/8/8/8/8/4K3 b - - 0 1",
          "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1",
          "4k3/8/8/8/3Pp3/8/8/4K3 b - d3 0 1",
          "1r2k3/P7/8/8/8/8/7p/4K3 w - - 0 1",
          "4k3/8/8/8/8/8/p7/1R2K3 b - - 0 1"}) {
        SCOPED_TRACE(fen);
        Board board(fen);
        const Board original(board);
        const auto before = board_test::snapshot_board(board);
        movegen::UnscoredMoves moves(board);
        for (Move move = moves.next(); !move.is_null(); move = moves.next()) {
            board.make(move);
            SCOPED_TRACE(move.str());
            expect_update_matches(original, board);
            board.unmake();
            board_test::expect_same_board_snapshot(board, before);
        }
        if (!board.is_check()) {
            board.make_null();
            EXPECT_EQ(board.neural_state(), before.neural_state);
            EXPECT_EQ(eval::evaluate(board),
                      eval::evaluate(before.neural_state, board.side_to_move()));
            board.unmake_null();
            board_test::expect_same_board_snapshot(board, before);
        }
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(&board.neural_state()) % 64, 0);
    }
}

TEST(HalfKpTest, LongHistoryRestoresAccumulatorsAcrossStorageGrowth) {
    Board board;
    const auto initial = board_test::snapshot_board(board);
    constexpr std::array cycle = {"g1f3", "g8f6", "f3g1", "f6g8"};
    // Exceed the initial search-headroom reservation without relying on addresses.
    for (int ply = 0; ply < 4 * engine::max_search_ply; ++ply) {
        const Move move = parse_uci_move(board, cycle[ply % 4]);
        ASSERT_FALSE(move.is_null());
        board.make(move);
        EXPECT_EQ(board.neural_state(), eval::refresh<eval::Backend::Scalar>(board));
        if (ply % 4 == 3) {
            const auto before_null = board.neural_state();
            board.make_null();
            EXPECT_EQ(board.neural_state(), before_null);
            board.unmake_null();
        }
    }
    while (board.can_unmake()) {
        board.unmake();
        EXPECT_EQ(board.neural_state(), eval::refresh<eval::Backend::Scalar>(board));
    }
    board_test::expect_same_board_snapshot(board, initial);
}

TEST(HalfKpTest, FusedKernelsPreserveBoundedSums) {
    using Row = std::array<std::int16_t, eval::accumulator_size>;
    std::array<Row, 2> removed;
    Row added, previous, expected, scalar;
    for (std::size_t removals = 0; removals <= 2; ++removals) {
        for (std::size_t additions = 0; additions <= 1; ++additions) {
            for (int i = 0; i < eval::accumulator_size; ++i) {
                // Bias + 30 weights stays just inside the decoder's 16-bit bound.
                const int sign = i % 2 == 0 ? 1 : -1;
                const int weight = sign * 1091;
                const int retained = sign * 17 + int(30 - std::max(removals, additions)) * weight;
                removed[0][i] = removed[1][i] = std::int16_t(weight);
                added[i] = std::int16_t(i % 4 < 2 ? weight : -weight);
                previous[i] = std::int16_t(retained + int(removals) * weight);
                expected[i] = std::int16_t(retained + int(additions) * added[i]);
            }
            scalar.fill(123);
            eval::kernels::update_scalar(
                previous.data(),
                scalar.data(),
                removals > 0 ? removed[0].data() : nullptr,
                removals > 1 ? removed[1].data() : nullptr,
                additions > 0 ? added.data() : nullptr);
            EXPECT_EQ(scalar, expected);
#if defined(__AVX2__)
            Row avx;
            avx.fill(-123);
            eval::kernels::update_avx2(
                previous.data(),
                avx.data(),
                removals > 0 ? removed[0].data() : nullptr,
                removals > 1 ? removed[1].data() : nullptr,
                additions > 0 ? added.data() : nullptr);
            EXPECT_EQ(avx, expected);
#endif
        }
    }
}

#if defined(__AVX2__)
TEST(HalfKpTest, Avx2MatchesEveryIntermediateAtClippingBoundaries) {
    eval::Accumulators state;
    constexpr std::array<std::int16_t, 12> values =
        {-32768, -8192, -129, -1, 0, 1, 63, 64, 126, 127, 128, 32767};
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 256; ++i)
            state.values[c][i] = values[(i + c) % values.size()];
    for (Color turn : {BLACK, WHITE})
        EXPECT_EQ(eval::trace<eval::Backend::Scalar>(eval::network(), state, turn),
                  eval::trace<eval::Backend::Avx2>(eval::network(), state, turn));
    std::array<std::uint8_t, 512> input;
    input.fill(127);
    std::array<std::int8_t, 512 * 32> weights;
    std::array<std::int32_t, 32> bias{}, scalar{}, avx{};
    for (int weight : {-128, 127}) {
        weights.fill(std::int8_t(weight));
        eval::kernels::dense_scalar(
            input.data(),
            weights.data(),
            bias.data(),
            scalar.data(),
            512,
            32);
        eval::kernels::dense_avx2(input.data(), weights.data(), bias.data(), avx.data(), 512, 32);
        EXPECT_EQ(scalar, avx);
    }
    constexpr std::array<std::int32_t, 10> clips = {
        std::numeric_limits<std::int32_t>::min(),
        -65,
        -1,
        0,
        63,
        64,
        8127,
        8128,
        8192,
        std::numeric_limits<std::int32_t>::max()};
    for (int i = 0; i < 32; ++i)
        scalar[i] = clips[i % clips.size()];
    std::array<std::uint8_t, 32> a{}, b{};
    eval::kernels::activate_scalar(scalar.data(), a.data());
    eval::kernels::activate_avx2(scalar.data(), b.data());
    EXPECT_EQ(a, b);
}

#endif
