#include "search/instrumentation.hpp"

#if LATRUNCULI_SEARCH_STATS

#include <format>
#include <numeric>

namespace search {

namespace {
std::uint64_t sum(const Counters::PerPly& values) {
    return std::accumulate(values.begin(), values.end(), std::uint64_t{0});
}
} // namespace

Instrumentation<true>& Instrumentation<true>::operator+=(const Instrumentation& other) {
    const auto add_array = [](Counters::PerPly& destination, const Counters::PerPly& source) {
        for (std::size_t ply = 0; ply < destination.size(); ++ply)
            destination[ply] += source[ply];
    };

    // Search traversal.
    add_array(counters.nodes, other.counters.nodes);
    add_array(counters.qnodes, other.counters.qnodes);
    counters.beta_cutoffs += other.counters.beta_cutoffs;
    counters.first_move_cutoffs += other.counters.first_move_cutoffs;
    add_array(counters.pvs_researches, other.counters.pvs_researches);

    // Aspiration windows.
    counters.aspiration_fail_lows += other.counters.aspiration_fail_lows;
    counters.aspiration_fail_highs += other.counters.aspiration_fail_highs;

    // Transposition table.
    add_array(counters.main_tt_probes, other.counters.main_tt_probes);
    add_array(counters.main_tt_hits, other.counters.main_tt_hits);
    add_array(counters.main_tt_cutoffs, other.counters.main_tt_cutoffs);
    add_array(counters.q_tt_probes, other.counters.q_tt_probes);
    add_array(counters.q_tt_hits, other.counters.q_tt_hits);
    add_array(counters.q_tt_cutoffs, other.counters.q_tt_cutoffs);

    // Pruning.
    add_array(counters.null_move_tries, other.counters.null_move_tries);
    add_array(counters.null_move_cutoffs, other.counters.null_move_cutoffs);
    add_array(counters.razor_tries, other.counters.razor_tries);
    add_array(counters.razor_cutoffs, other.counters.razor_cutoffs);
    add_array(counters.futility_skips, other.counters.futility_skips);

    // Late move reductions.
    add_array(counters.lmr_tries, other.counters.lmr_tries);
    add_array(counters.lmr_researches, other.counters.lmr_researches);

    // Capture LMR.
    counters.capture_eligible += other.counters.capture_eligible;
    counters.capture_nonzero += other.counters.capture_nonzero;
    counters.capture_increased += other.counters.capture_increased;
    counters.capture_decreased += other.counters.capture_decreased;
    counters.capture_researches += other.counters.capture_researches;

    // Quiet history.
    counters.quiet_cutoffs += other.counters.quiet_cutoffs;
    counters.quiet_penalty_eligible_nodes += other.counters.quiet_penalty_eligible_nodes;
    counters.quiet_penalty_candidates += other.counters.quiet_penalty_candidates;
    counters.quiet_penalty_updates += other.counters.quiet_penalty_updates;
    return *this;
}

std::string Instrumentation<true>::str() const {
    const Counters& c = counters;
    // Keep diagnostic labels stable; "failed-quiets" counts quiet penalty candidates.
    return std::format(
        "\nNodes: total={} qnodes={} beta-cutoffs={} first-move-cutoffs={} pvs-researches={}\n"
        "Aspiration: fail-low={} fail-high={}\n"
        "TT: main probes={} hits={} cutoffs={}; q probes={} hits={} cutoffs={}\n"
        "Pruning: null tries={} cutoffs={}; razor tries={} cutoffs={}; futility-skips={}\n"
        "CaptureLMR: eligible={} nonzero={} increased={} decreased={} re-searches={}\n"
        "LMR: tries={} re-searches={}\n"
        "QuietHistory: quiet-cutoffs={} malus-eligible={} failed-quiets={} malus-updates={}\n",
        sum(c.nodes),
        sum(c.qnodes),
        c.beta_cutoffs,
        c.first_move_cutoffs,
        sum(c.pvs_researches),
        c.aspiration_fail_lows,
        c.aspiration_fail_highs,
        sum(c.main_tt_probes),
        sum(c.main_tt_hits),
        sum(c.main_tt_cutoffs),
        sum(c.q_tt_probes),
        sum(c.q_tt_hits),
        sum(c.q_tt_cutoffs),
        sum(c.null_move_tries),
        sum(c.null_move_cutoffs),
        sum(c.razor_tries),
        sum(c.razor_cutoffs),
        sum(c.futility_skips),
        c.capture_eligible,
        c.capture_nonzero,
        c.capture_increased,
        c.capture_decreased,
        c.capture_researches,
        sum(c.lmr_tries),
        sum(c.lmr_researches),
        c.quiet_cutoffs,
        c.quiet_penalty_eligible_nodes,
        c.quiet_penalty_candidates,
        c.quiet_penalty_updates);
}

} // namespace search

#endif
