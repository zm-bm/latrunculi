#pragma once

#include <bit>
#include <cassert>

#include "core/types.hpp"

namespace bb {

// Base masks used to build file/rank masks.
inline constexpr Bitboard file1_mask = 0x0101010101010101ULL;
inline constexpr Bitboard rank1_mask = 0xFFULL;

// Single-square mask.
constexpr Bitboard set(const Square sq) {
    return 0x1ULL << sq;
}

// Combined mask for multiple squares.
template <typename... Squares>
constexpr Bitboard set(const Squares... sqs) {
    return (set(sqs) | ...);
}

// Mask with sq cleared.
constexpr Bitboard clear_mask(const Square sq) {
    return ~set(sq);
}

// Sets sq in-place; idempotent.
constexpr void add(Bitboard& bitboard, const Square sq) {
    bitboard |= set(sq);
}

// Clears sq in-place; idempotent.
constexpr void remove(Bitboard& bitboard, const Square sq) {
    bitboard &= clear_mask(sq);
}

// Moves occupancy from one square to another using idempotent add/remove.
constexpr void move(Bitboard& bitboard, const Square from, const Square to) {
    remove(bitboard, from);
    add(bitboard, to);
}

// Tests whether sq is present.
constexpr bool contains(const Bitboard bitboard, const Square sq) {
    return bitboard & set(sq);
}

// Whole-file mask.
constexpr Bitboard file(const File file) {
    return file1_mask << file;
}

// Whole-rank mask.
constexpr Bitboard rank(const Rank rank) {
    return rank1_mask << (rank * 8);
}

// Rank mask from color C's side of the board.
template <Color C>
constexpr Bitboard relative_rank(const Rank rank) {
    return bb::rank(Rank(int(rank) ^ (int(~C) * 7)));
}

// Number of occupied squares.
constexpr int count(const Bitboard bitboard) {
    return std::popcount(bitboard);
}

// True when at least two bits are set.
constexpr bool is_many(const Bitboard bitboard) {
    return bitboard & (bitboard - 1);
}

// True when exactly one bit is set.
constexpr bool is_one(const Bitboard bitboard) {
    return bitboard && !is_many(bitboard);
}

// Requires nonzero input; returns the lowest set bit as a mask.
constexpr Bitboard lsb_mask(const Bitboard bitboard) {
    assert(bitboard);
    return bitboard & -bitboard;
}

// Requires nonzero input; returns the lowest occupied square.
constexpr Square lsb(const Bitboard bitboard) {
    assert(bitboard);
    return Square(std::countr_zero(bitboard));
}

// Requires nonzero input; returns the highest occupied square.
constexpr Square msb(const Bitboard bitboard) {
    assert(bitboard);
    return Square(63 - std::countl_zero(bitboard));
}

// Frontmost occupied square from color C's perspective.
template <Color C>
constexpr Square frontmost(const Bitboard bitboard) {
    return (C == WHITE) ? msb(bitboard) : lsb(bitboard);
}

// Pops and returns the lowest occupied square.
constexpr Square lsb_pop(Bitboard& bitboard) {
    const Square sq = lsb(bitboard);
    bitboard &= bitboard - 1;
    return sq;
}

// Pops and returns the highest occupied square.
constexpr Square msb_pop(Bitboard& bitboard) {
    const Square sq = msb(bitboard);
    remove(bitboard, sq);
    return sq;
}

// Pops in front-to-back order from color C's perspective.
template <Color C>
constexpr Square pop(Bitboard& bitboard) {
    return (C == WHITE) ? msb_pop(bitboard) : lsb_pop(bitboard);
}

// Iterates occupied squares without mutating the caller's bitboard.
template <Color C, typename Func>
inline void scan(Bitboard bitboard, Func action) {
    while (bitboard)
        action(bb::pop<C>(bitboard));
}

} // namespace bb
