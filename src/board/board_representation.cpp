#include "board/board.hpp"

#include <algorithm>
#include <type_traits>

#include "board/ply_state.hpp"

static_assert(std::is_nothrow_copy_constructible_v<PlyState>);
static_assert(std::is_nothrow_copy_assignable_v<PlyState>);

Board::Board(std::string_view fen) {
    ply_states.reserve(engine::max_search_ply + 1);
    ply_states.emplace_back();
    load_fen(fen);
}

Board::Board(const Board& source) {
    *this = source;
}

Board& Board::operator=(const Board& source) {
    if (this == &source)
        return *this;

    assert(!source.ply_states.empty());

    // Allocate copied history plus search headroom before replacing the position.
    ply_states.reserve(source.ply_states.size() + engine::max_search_ply);
    ply_states.assign(source.ply_states.begin(), source.ply_states.end());

    piece_bb = source.piece_bb;
    for (int color = 0; color < N_COLORS; ++color)
        std::copy_n(source.piece_counts[color], N_PIECETYPES, piece_counts[color]);
    std::copy_n(source.squares, N_SQUARES, squares);
    king_square = source.king_square;
    turn = source.turn;
    absolute_ply = source.absolute_ply;
    cached_base_terms = source.cached_base_terms;

    return *this;
}

// Recompute the Zobrist key from piece placement and rule state.
PositionKey Board::recompute_key() const noexcept {
    PositionKey zkey = 0;

    for (auto sq = A1; sq != INVALID; ++sq) {
        auto piece = piece_on(sq);
        if (piece != NO_PIECE)
            zkey ^= zob::hash_piece(color_of(piece), type_of(piece), sq);
    }

    if (turn == BLACK)
        zkey ^= zob::hash_turn();
    if (has_castling_right(CASTLE_KINGSIDE, WHITE))
        zkey ^= zob::hash_castle(CASTLE_KINGSIDE, WHITE);
    if (has_castling_right(CASTLE_QUEENSIDE, WHITE))
        zkey ^= zob::hash_castle(CASTLE_QUEENSIDE, WHITE);
    if (has_castling_right(CASTLE_KINGSIDE, BLACK))
        zkey ^= zob::hash_castle(CASTLE_KINGSIDE, BLACK);
    if (has_castling_right(CASTLE_QUEENSIDE, BLACK))
        zkey ^= zob::hash_castle(CASTLE_QUEENSIDE, BLACK);

    const Square enpassant_target = legal_enpassant_target();
    if (enpassant_target != INVALID)
        zkey ^= zob::hash_ep(enpassant_target);

    return zkey;
}

// Recompute the Board-owned HCE base terms independently of the incremental cache.
eval::BaseTerms Board::recompute_base_terms() const noexcept {
    eval::BaseTerms result;

    for (Square square = A1; square != INVALID; ++square) {
        const Piece piece = piece_on(square);
        if (piece != NO_PIECE)
            result.add_piece(type_of(piece), color_of(piece), square);
    }

    return result;
}
