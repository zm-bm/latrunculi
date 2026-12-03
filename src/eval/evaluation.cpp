#include "eval/evaluation.hpp"

#include <algorithm>
#include <cassert>

#include "board/board.hpp"
#include "eval/kernels.hpp"
#include "eval/network.hpp"
#include "search/parameters.hpp"

namespace eval {
    
namespace kernels {
void add_scalar(std::int16_t* destination, const std::int16_t* row) {
    for (int i = 0; i < accumulator_size; ++i)
        destination[i] = std::int16_t(destination[i] + int(row[i]));
}

void update_scalar(const std::int16_t* previous,
                   std::int16_t* destination,
                   const std::int16_t* removed_first,
                   const std::int16_t* removed_second,
                   const std::int16_t* added) {
    for (int i = 0; i < accumulator_size; ++i) {
        int sum = previous[i];
        if (removed_first)
            sum -= removed_first[i];
        if (removed_second)
            sum -= removed_second[i];
        if (added)
            sum += added[i];
        destination[i] = std::int16_t(sum);
    }
}

void transform_scalar(const std::int16_t* input, std::uint8_t* output) {
    for (int i = 0; i < accumulator_size; ++i)
        output[i] = std::uint8_t(std::clamp(int(input[i]), 0, activation_max));
}

void dense_scalar(const std::uint8_t* input,
                  const std::int8_t* weights,
                  const std::int32_t* bias,
                  std::int32_t* output,
                  int input_count,
                  int output_count) {
    for (int i = 0; i < output_count; ++i) {
        std::int32_t sum = bias[i];
        for (int j = 0; j < input_count; ++j)
            sum += int(input[j]) * int(weights[i * input_count + j]);
        output[i] = sum;
    }
}

void activate_scalar(const std::int32_t* input, std::uint8_t* output) {
    for (int i = 0; i < layer_width; ++i)
        output[i] =
            std::uint8_t(std::min(activation_max, std::max(0, input[i]) / activation_scale));
}
} // namespace kernels

namespace {

template <Backend>
struct Kernels;

template <>
struct Kernels<Backend::Scalar> {
    static constexpr auto add = kernels::add_scalar;
    static constexpr auto update = kernels::update_scalar;
    static constexpr auto transform = kernels::transform_scalar;
    static constexpr auto dense = kernels::dense_scalar;
    static constexpr auto activate = kernels::activate_scalar;
};

#if defined(__AVX2__)
template <>
struct Kernels<Backend::Avx2> {
    static constexpr auto add = kernels::add_avx2;
    static constexpr auto update = kernels::update_avx2;
    static constexpr auto transform = kernels::transform_avx2;
    static constexpr auto dense = kernels::dense_avx2;
    static constexpr auto activate = kernels::activate_avx2;
};
#endif

} // namespace

template <Backend backend>
void refresh(const Board& board, Accumulators& state, Color perspective) {
    using K = Kernels<backend>;

    const auto& net = network();
    state.values[perspective] = net.bias;
    const auto king = board.king_sq(perspective);
    for (Square square = A1; square != INVALID; ++square) {
        const auto piece = board.piece_on(square);
        if (piece == NO_PIECE || type_of(piece) == KING)
            continue;
        const int index = feature(perspective, king, color_of(piece), type_of(piece), square);
        K::add(state.values[perspective].data(), net.weights.data() + index * accumulator_size);
    }
}

template <Backend backend>
Accumulators refresh(const Board& board) {
    Accumulators result;
    refresh<backend>(board, result, WHITE);
    refresh<backend>(board, result, BLACK);
    return result;
}

template <Backend backend>
void update(const Board& board,
            const Accumulators& previous,
            Accumulators& next,
            const PieceChanges& changes) {
    assert(&previous != &next);
    assert(changes.removed_count <= changes.removed.size());
    using K = Kernels<backend>;

    const auto* weights = network().weights.data();
    for (Color perspective : {BLACK, WHITE}) {
        if (changes.moved_king == perspective) {
            refresh<backend>(board, next, perspective);
            continue;
        }
        const Square king = board.king_sq(perspective);
        const auto row = [&](PieceChanges::PieceSquare entry) {
            const int index = feature(
                perspective,
                king,
                color_of(entry.piece),
                type_of(entry.piece),
                entry.square);
            return weights + index * accumulator_size;
        };
        const auto* removed_first = changes.removed_count > 0 ? row(changes.removed[0]) : nullptr;
        const auto* removed_second = changes.removed_count > 1 ? row(changes.removed[1]) : nullptr;
        const auto* added = changes.added ? row(*changes.added) : nullptr;
        // Removing first keeps every intermediate within the decoder's bound
        // for a bias plus at most 30 non-king feature rows.
        K::update(previous.values[perspective].data(),
                  next.values[perspective].data(),
                  removed_first,
                  removed_second,
                  added);
    }
}

template <Backend backend>
Trace trace(const Network& network, const Accumulators& state, Color turn) {
    using K = Kernels<backend>;

    Trace result;
    K::transform(state.values[turn].data(), result.transformed.data());
    K::transform(state.values[~turn].data(), result.transformed.data() + accumulator_size);
    K::dense(result.transformed.data(),
             network.first.weights.data(),
             network.first.bias.data(),
             result.first_sums.data(),
             transformed_size,
             layer_width);
    K::activate(result.first_sums.data(), result.first.data());
    K::dense(result.first.data(),
             network.second.weights.data(),
             network.second.bias.data(),
             result.second_sums.data(),
             layer_width,
             layer_width);
    K::activate(result.second_sums.data(), result.second.data());
    K::dense(result.second.data(),
             network.output.weights.data(),
             network.output.bias.data(),
             &result.numerator,
             layer_width,
             1);
    result.raw = result.numerator / output_divisor;
    return result;
}

// Keep the scalar reference available to tests.
template void refresh<Backend::Scalar>(const Board&, Accumulators&, Color);
template Accumulators refresh<Backend::Scalar>(const Board&);
template void update<Backend::Scalar>(
    const Board&,
    const Accumulators&,
    Accumulators&,
    const PieceChanges&);
template Trace trace<Backend::Scalar>(const Network&, const Accumulators&, Color);

#if defined(__AVX2__)
template void refresh<Backend::Avx2>(const Board&, Accumulators&, Color);
template Accumulators refresh<Backend::Avx2>(const Board&);
template void update<Backend::Avx2>(
    const Board&,
    const Accumulators&,
    Accumulators&,
    const PieceChanges&);
template Trace trace<Backend::Avx2>(const Network&, const Accumulators&, Color);
#endif

int raw(const Accumulators& state, Color turn) {
    return trace(network(), state, turn).raw;
}

Score adapt(int value) noexcept {
    // Keep Stockfish 12's output scale; tempo is added in internal score units.
    const auto neural = std::int64_t(value) * 5 / 4 + search::parameters.tempo_bonus;
    return Score(std::clamp(neural, -std::int64_t(static_limit), std::int64_t(static_limit)));
}

Score evaluate(const Accumulators& state, Color turn) {
    return adapt(raw(state, turn));
}

Score evaluate(const Board& board) {
    return evaluate(board.neural_state(), board.side_to_move());
}
} // namespace eval
