#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "core/constants.hpp"

namespace search {

constexpr bool stats_enabled = LATRUNCULI_SEARCH_STATS;

struct Counters {
    using PerPly = std::array<std::uint64_t, engine::max_search_ply>;

    // Search traversal.
    PerPly nodes{};
    PerPly qnodes{};
    std::uint64_t beta_cutoffs{};
    std::uint64_t first_move_cutoffs{};
    PerPly pvs_researches{};

    // Aspiration windows.
    std::uint64_t aspiration_fail_lows{};
    std::uint64_t aspiration_fail_highs{};

    // Transposition table.
    PerPly main_tt_probes{};
    PerPly main_tt_hits{};
    PerPly main_tt_cutoffs{};
    PerPly q_tt_probes{};
    PerPly q_tt_hits{};
    PerPly q_tt_cutoffs{};

    // Pruning.
    PerPly null_move_tries{};
    PerPly null_move_cutoffs{};
    PerPly razor_tries{};
    PerPly razor_cutoffs{};
    PerPly futility_skips{};

    // Late move reductions.
    PerPly lmr_tries{};
    PerPly lmr_researches{};

    // Capture LMR.
    std::uint64_t capture_eligible{};
    std::uint64_t capture_nonzero{};
    std::uint64_t capture_increased{};
    std::uint64_t capture_decreased{};
    std::uint64_t capture_researches{};

    // Quiet history.
    std::uint64_t quiet_cutoffs{};
    std::uint64_t quiet_penalty_eligible_nodes{};
    std::uint64_t quiet_penalty_candidates{};
    std::uint64_t quiet_penalty_updates{};
};

template <bool Enable = stats_enabled>
class Instrumentation;

template <>
class Instrumentation<false> {
public:
    void capture_lmr(bool, int, int, int) {}
    void capture_research(bool, bool) {}
    void reset() {}
    void node(int) {}
    void qnode(int) {}
    void beta_cutoff(int, int) {}
    void pvs_research(int) {}
    void aspiration_fail_low() {}
    void aspiration_fail_high() {}
    void main_tt_probe(int) {}
    void main_tt_hit(int) {}
    void main_tt_cutoff(int) {}
    void q_tt_probe(int) {}
    void q_tt_hit(int) {}
    void q_tt_cutoff(int) {}
    void null_move_try(int) {}
    void null_move_cutoff(int) {}
    void razor_try(int) {}
    void razor_cutoff(int) {}
    void futility_skip(int) {}
    void lmr_try(int) {}
    void lmr_research(int) {}
    void quiet_cutoff(int) {}
    void quiet_penalty_eligible_node(int) {}
    void quiet_penalty_candidate(int) {}
    void quiet_penalty_update(int) {}
    std::string str() const { return {}; }
    Instrumentation& operator+=(const Instrumentation&) { return *this; }
};

template <>
class Instrumentation<true> {
public:
    Instrumentation() = default;
    explicit Instrumentation(const Counters& values)
        : counters(values) {}

    void capture_lmr(bool eligible, int raw_history, int base_reduction, int reduction) {
        if (!eligible)
            return;
        ++counters.capture_eligible;
        counters.capture_nonzero += raw_history != 0;
        counters.capture_increased += reduction > base_reduction;
        counters.capture_decreased += reduction < base_reduction;
    }
    // Count re-searches of captures whose reduction was changed by history.
    void capture_research(bool eligible, bool adjusted) {
        counters.capture_researches += eligible && adjusted;
    }
    void reset() { counters = {}; }
    void node(int ply) {
        if (valid(ply))
            ++counters.nodes[ply];
    }
    void qnode(int ply) {
        if (valid(ply)) {
            ++counters.nodes[ply];
            ++counters.qnodes[ply];
        }
    }
    void beta_cutoff(int ply, int move_index) {
        if (valid(ply) && move_index > 0) {
            ++counters.beta_cutoffs;
            if (move_index == 1)
                ++counters.first_move_cutoffs;
        }
    }
    void pvs_research(int ply) {
        if (valid(ply))
            ++counters.pvs_researches[ply];
    }
    void aspiration_fail_low() { ++counters.aspiration_fail_lows; }
    void aspiration_fail_high() { ++counters.aspiration_fail_highs; }
    void main_tt_probe(int ply) {
        if (valid(ply))
            ++counters.main_tt_probes[ply];
    }
    void main_tt_hit(int ply) {
        if (valid(ply))
            ++counters.main_tt_hits[ply];
    }
    void main_tt_cutoff(int ply) {
        if (valid(ply))
            ++counters.main_tt_cutoffs[ply];
    }
    void q_tt_probe(int ply) {
        if (valid(ply))
            ++counters.q_tt_probes[ply];
    }
    void q_tt_hit(int ply) {
        if (valid(ply))
            ++counters.q_tt_hits[ply];
    }
    void q_tt_cutoff(int ply) {
        if (valid(ply))
            ++counters.q_tt_cutoffs[ply];
    }
    void null_move_try(int ply) {
        if (valid(ply))
            ++counters.null_move_tries[ply];
    }
    void null_move_cutoff(int ply) {
        if (valid(ply))
            ++counters.null_move_cutoffs[ply];
    }
    void razor_try(int ply) {
        if (valid(ply))
            ++counters.razor_tries[ply];
    }
    void razor_cutoff(int ply) {
        if (valid(ply))
            ++counters.razor_cutoffs[ply];
    }
    void futility_skip(int ply) {
        if (valid(ply))
            ++counters.futility_skips[ply];
    }
    void lmr_try(int ply) {
        if (valid(ply))
            ++counters.lmr_tries[ply];
    }
    void lmr_research(int ply) {
        if (valid(ply))
            ++counters.lmr_researches[ply];
    }
    void quiet_cutoff(int depth) {
        if (valid(depth))
            ++counters.quiet_cutoffs;
    }
    void quiet_penalty_eligible_node(int depth) {
        if (valid(depth))
            ++counters.quiet_penalty_eligible_nodes;
    }
    void quiet_penalty_candidate(int depth) {
        if (valid(depth))
            ++counters.quiet_penalty_candidates;
    }
    void quiet_penalty_update(int depth) {
        if (valid(depth))
            ++counters.quiet_penalty_updates;
    }

    Instrumentation& operator+=(const Instrumentation& other);
    const Counters& raw_counters() const { return counters; }
    std::string str() const;

private:
    static bool valid(int index) { return index >= 0 && index < engine::max_search_ply; }
    Counters counters;
};

} // namespace search
