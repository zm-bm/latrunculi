#include "board/board.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "core/move_geometry.hpp"
#include "core/notation.hpp"

namespace {

// A legally reachable position contains at most 32 pieces.
constexpr std::size_t max_legal_pieces = 32;

bool is_digit(char ch) {
    return ch >= '0' && ch <= '9';
}

int parse_int(std::string_view field, const char* name) {
    if (field.empty())
        throw std::invalid_argument(std::string("invalid fen, missing ") + name);

    for (char ch : field) {
        if (!is_digit(ch))
            throw std::invalid_argument(std::string("invalid fen, invalid ") + name);
    }

    int value = 0;
    const auto [ptr, ec] = std::from_chars(field.data(), field.data() + field.size(), value);
    if (ec != std::errc{} || ptr != field.data() + field.size())
        throw std::invalid_argument(std::string("invalid fen, invalid ") + name);

    return value;
}

std::uint8_t parse_uint8(std::string_view field, const char* name) {
    const int value = parse_int(field, name);
    if (value > std::numeric_limits<std::uint8_t>::max())
        throw std::invalid_argument(std::string("invalid fen, invalid ") + name);
    return static_cast<std::uint8_t>(value);
}

Piece parse_piece(char symbol) {
    switch (symbol) {
        case 'P': return W_PAWN;
        case 'N': return W_KNIGHT;
        case 'B': return W_BISHOP;
        case 'R': return W_ROOK;
        case 'Q': return W_QUEEN;
        case 'K': return W_KING;
        case 'p': return B_PAWN;
        case 'n': return B_KNIGHT;
        case 'b': return B_BISHOP;
        case 'r': return B_ROOK;
        case 'q': return B_QUEEN;
        case 'k': return B_KING;
        default:  throw std::invalid_argument("invalid fen, invalid piece placement");
    }
}

std::array<Piece, N_SQUARES> parse_piece_placement(std::string_view field) {
    std::array<Piece, N_SQUARES> pieces{};
    std::size_t piece_count = 0;
    int white_kings = 0;
    int black_kings = 0;
    int file = 0;
    int rank = 7;

    for (char ch : field) {
        if (is_digit(ch)) {
            if (ch == '0')
                throw std::invalid_argument("invalid fen, invalid piece placement");
            file += int(ch - '0');
            if (file > 8)
                throw std::invalid_argument("invalid fen, invalid piece placement");
        } else if (ch == '/') {
            if (file != 8 || rank == 0)
                throw std::invalid_argument("invalid fen, invalid piece placement");
            --rank;
            file = 0;
        } else {
            if (file >= 8)
                throw std::invalid_argument("invalid fen, invalid piece placement");

            const Piece piece = parse_piece(ch);
            if (type_of(piece) == PAWN && (rank == 0 || rank == 7))
                throw std::invalid_argument("invalid fen, invalid pawn placement");
            if (type_of(piece) == KING)
                (color_of(piece) == WHITE ? white_kings : black_kings)++;
            if (piece_count == max_legal_pieces)
                throw std::invalid_argument("invalid fen, too many pieces");

            pieces[square::make(File(file), Rank(rank))] = piece;
            ++piece_count;
            ++file;
        }
    }

    if (rank != 0 || file != 8 || white_kings != 1 || black_kings != 1)
        throw std::invalid_argument("invalid fen, invalid piece placement");
    return pieces;
}

} // namespace

// Replaces the position and move history; invalid FEN leaves the Board unchanged.
void Board::load_fen(std::string_view fen) {
    std::istringstream input{std::string(fen)};
    std::vector<std::string> fields;
    std::string field;

    while (input >> field)
        fields.push_back(field);

    if (fields.size() != 4 && fields.size() != 6)
        throw std::invalid_argument("invalid fen, must have 4 or 6 fields");

    const auto pieces = parse_piece_placement(fields[0]);
    Color side_to_move;
    if (fields[1] == "w")
        side_to_move = WHITE;
    else if (fields[1] == "b")
        side_to_move = BLACK;
    else
        throw std::invalid_argument("invalid fen, invalid side to move");

    CastlingRights castling_rights = NO_CASTLE;
    if (fields[2] != "-") {
        constexpr std::string_view order = "KQkq";
        std::size_t next = 0;
        for (char ch : fields[2]) {
            const std::size_t pos = order.find(ch, next);
            if (pos == std::string_view::npos)
                throw std::invalid_argument("invalid fen, invalid castling rights");
            next = pos + 1;

            // Generation relies on rights implying the original king and rook.
            const Color color = pos < 2 ? WHITE : BLACK;
            const auto& castling =
                move_geometry::castling(pos % 2 == 0 ? CASTLE_KINGSIDE : CASTLE_QUEENSIDE, color);
            if (pieces[castling.king_from] != make_piece(color, KING)
                || pieces[castling.rook_from] != make_piece(color, ROOK))
                throw std::invalid_argument("invalid fen, castling pieces missing or misplaced");

            switch (ch) {
                case 'K': castling_rights |= W_KINGSIDE; break;
                case 'Q': castling_rights |= W_QUEENSIDE; break;
                case 'k': castling_rights |= B_KINGSIDE; break;
                case 'q': castling_rights |= B_QUEENSIDE; break;
                default:  break;
            }
        }
    }

    Square enpassant_target = INVALID;
    if (fields[3] != "-") {
        const auto& target = fields[3];
        const char expected_rank = (side_to_move == WHITE) ? '6' : '3';
        if (target.size() != 2 || target[0] < 'a' || target[0] > 'h' || target[1] != expected_rank)
            throw std::invalid_argument("invalid fen, invalid en passant square");
        enpassant_target = parse_square(target);
    }

    std::uint8_t halfmove_clock = 0;
    int fullmove_number = 1;
    if (fields.size() == 6) {
        halfmove_clock = parse_uint8(fields[4], "halfmove clock");
        fullmove_number = parse_int(fields[5], "fullmove number");
        if (fullmove_number == 0)
            throw std::invalid_argument("invalid fen, invalid fullmove number");
    }

    // Commit only after every field has been validated.
    piece_bb = {};
    for (auto& counts : piece_counts)
        std::fill_n(counts, N_PIECETYPES, 0);
    cached_base_terms = {};
    std::fill_n(squares, N_SQUARES, NO_PIECE);
    king_square.fill(INVALID);
    ply_states.resize(1);
    ply_state() = PlyState{};

    for (Square square = A1; square != INVALID; ++square) {
        const Piece piece = pieces[square];
        if (piece == NO_PIECE)
            continue;
        add_piece<false>(square, color_of(piece), type_of(piece));
        if (type_of(piece) == KING)
            king_square[color_of(piece)] = square;
    }

    auto& state = ply_state();
    turn = side_to_move;
    state.castling_rights = castling_rights;
    state.enpassant_target = enpassant_target;
    state.halfmove_clock = halfmove_clock;
    absolute_ply = 2 * std::int64_t(fullmove_number - 1) + (turn == WHITE ? 0 : 1);

    refresh_tactical_cache();
    refresh_legal_enpassant_target();
    state.zkey = recompute_key();
}

std::string Board::to_fen() const {
    std::ostringstream output;
    int empty_squares = 0;

    auto flush_empty_squares = [&]() {
        if (empty_squares > 0) {
            output << empty_squares;
            empty_squares = 0;
        }
    };

    for (Rank rank = RANK8; rank >= RANK1; --rank) {
        for (File file = FILE1; file <= FILE8; ++file) {
            const Piece piece = piece_on(file, rank);
            if (piece != NO_PIECE) {
                flush_empty_squares();
                output << piece;
            } else {
                ++empty_squares;
            }
        }

        flush_empty_squares();
        if (rank != RANK1)
            output << '/';
    }

    output << (turn == WHITE ? " w " : " b ");

    if (has_castling_rights(WHITE) || has_castling_rights(BLACK)) {
        if (has_castling_right(CASTLE_KINGSIDE, WHITE))
            output << 'K';
        if (has_castling_right(CASTLE_QUEENSIDE, WHITE))
            output << 'Q';
        if (has_castling_right(CASTLE_KINGSIDE, BLACK))
            output << 'k';
        if (has_castling_right(CASTLE_QUEENSIDE, BLACK))
            output << 'q';
    } else {
        output << '-';
    }

    const Square enpassant_target = this->enpassant_target();
    output << ' ' << (enpassant_target != INVALID ? to_string(enpassant_target) : "-");
    output << ' ' << +halfmove_clock() << ' ' << fullmove_number();

    return output.str();
}
