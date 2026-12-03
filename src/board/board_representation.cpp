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
    std::copy_n(source.squares, N_SQUARES, squares);
    king_square = source.king_square;
    turn = source.turn;
    absolute_ply = source.absolute_ply;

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
