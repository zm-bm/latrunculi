#pragma once

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <vector>

#include "core/constants.hpp"
#include "core/move.hpp"
#include "core/types.hpp"

namespace search {

struct Limits {
    static constexpr int max_depth = engine::max_search_depth;

    int depth = max_depth;
    bool infinite{false};
    bool ponder{false};

    std::optional<Milliseconds> movetime;
    std::optional<NodeCount> nodes;
    std::optional<Milliseconds> wtime;
    std::optional<Milliseconds> btime;
    std::optional<Milliseconds> winc;
    std::optional<Milliseconds> binc;
    std::optional<int> movestogo;
    std::optional<int> mate;
    std::vector<Move> root_moves;

    // Normalize accepted requests before configuring workers; absent limits stay unset.
    void normalize() noexcept {
        depth = std::clamp(depth, 1, max_depth);
        const auto clamp_minimum = [](auto& value, auto minimum) {
            if (value)
                *value = std::max(*value, minimum);
        };
        clamp_minimum(movetime, Milliseconds{1});
        clamp_minimum(wtime, Milliseconds{0});
        clamp_minimum(btime, Milliseconds{0});
        clamp_minimum(winc, Milliseconds{0});
        clamp_minimum(binc, Milliseconds{0});
        clamp_minimum(movestogo, 1);
        clamp_minimum(mate, 1);
    }

    [[nodiscard]]
    bool allows_root_move(Move move) const noexcept {
        return root_moves.empty()
            || std::find(root_moves.begin(), root_moves.end(), move) != root_moves.end();
    }

    [[nodiscard]]
    bool has_mate_within_limit(Score value) const noexcept {
        if (!mate || *mate <= 0 || std::abs(value) <= scores::mate_bound)
            return false;

        const int distance_in_plies = scores::mate - std::abs(value);
        const int distance_in_moves = (distance_in_plies + 1) / 2;
        return distance_in_moves <= *mate;
    }
};

} // namespace search
