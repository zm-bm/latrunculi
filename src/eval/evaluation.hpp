#pragma once

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/piece.hpp"
#include "core/square.hpp"
#include "core/types.hpp"

class Board;

namespace eval {

// Fixed HalfKP architecture and score scales.
// Each king group contains five non-king piece types for both colors and one reserved slot.
inline constexpr int king_feature_stride = 1 + N_COLORS * 5 * N_SQUARES;
inline constexpr int feature_count = N_SQUARES * king_feature_stride;
inline constexpr int accumulator_size = 256;
inline constexpr int transformed_size = 2 * accumulator_size;
inline constexpr int layer_width = 32;
inline constexpr int activation_max = 127;
inline constexpr int activation_shift = 6;
inline constexpr int activation_scale = 1 << activation_shift;
inline constexpr int output_divisor = 16;
inline constexpr int static_limit = 30000;

enum class Backend { Scalar, Avx2 };

#if defined(__AVX2__)
inline constexpr Backend compiled_backend = Backend::Avx2;
#else
inline constexpr Backend compiled_backend = Backend::Scalar;
#endif

struct Network;

constexpr const char* backend_name() noexcept {
    return compiled_backend == Backend::Avx2 ? "AVX2" : "SCALAR";
}

struct alignas(64) Accumulators {
    std::array<std::array<std::int16_t, accumulator_size>, N_COLORS> values{};
    bool operator==(const Accumulators&) const = default;
};

// Non-king feature changes for one move, independent of either perspective.
struct PieceChanges {
    struct PieceSquare {
        Piece piece;
        Square square;
    };
    std::array<PieceSquare, 2> removed{};
    std::optional<PieceSquare> added;
    std::size_t removed_count{};
    std::optional<Color> moved_king;

    void remove(Piece piece, Square square) {
        assert(piece != NO_PIECE && type_of(piece) != KING);
        assert(removed_count < removed.size());
        removed[removed_count++] = {piece, square};
    }

    void add(Piece piece, Square square) {
        assert(piece != NO_PIECE && type_of(piece) != KING);
        assert(!added);
        added = PieceSquare{piece, square};
    }
};

struct Trace {
    std::array<std::uint8_t, transformed_size> transformed{};
    std::array<std::int32_t, layer_width> first_sums{};
    std::array<std::int32_t, layer_width> second_sums{};
    std::array<std::uint8_t, layer_width> first{};
    std::array<std::uint8_t, layer_width> second{};
    std::int32_t numerator{};
    int raw{};
    bool operator==(const Trace&) const = default;
};

// Legacy HalfKP rotates both the piece square and the friendly king for Black.
constexpr int feature(Color perspective, Square king, Color color, PieceType piece, Square square) {
    const int rotation = perspective == BLACK ? 63 : 0;
    return (int(square) ^ rotation)
        + 1
        + (int(piece) - 1) * (int(N_COLORS) * N_SQUARES)
        + (color != perspective ? N_SQUARES : 0)
        + king_feature_stride * (int(king) ^ rotation);
}

// Accumulator maintenance.
template <Backend backend = compiled_backend>
void refresh(const Board& board, Accumulators& state, Color perspective);

template <Backend backend = compiled_backend>
Accumulators refresh(const Board& board);

// The resulting board supplies king squares and any full refresh. Source and
// destination belong to distinct history entries; the source remains unchanged.
template <Backend backend = compiled_backend>
void update(const Board& board,
            const Accumulators& previous,
            Accumulators& next,
            const PieceChanges& changes);

// Inference and adaptation to search scores.
template <Backend backend = compiled_backend>
Trace trace(const Network& network, const Accumulators& state, Color turn);

int raw(const Accumulators& state, Color turn);
Score adapt(int value) noexcept;
Score evaluate(const Accumulators& state, Color turn);
[[nodiscard]]
Score evaluate(const Board& board);

} // namespace eval
