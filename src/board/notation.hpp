#pragma once

#include <format>
#include <string>
#include <string_view>

class Board;
struct Move;

// Returns NULL_MOVE when the text does not identify a legal move.
[[nodiscard]]
Move parse_uci_move(const Board& board, std::string_view text);

[[nodiscard]]
std::string to_san(const Board& board, Move move);

template <>
struct std::formatter<Board> {
    constexpr auto parse(std::format_parse_context& ctx) { return ctx.begin(); }

    std::format_context::iterator format(const Board& board, std::format_context& ctx) const;
};
