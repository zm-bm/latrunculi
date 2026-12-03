#pragma once

#include <array>
#include <iosfwd>
#include <string>
#include <string_view>

#include "board/material_values.hpp"

namespace search {

// Values used by evaluation, search, ordering and learning. Recipes own campaign settings.
struct Parameters {
    // Score margins use NNUE's native internal units.
    std::array<int, 4> futility_margin{0, 227, 396, 551};
    std::array<int, 4> razor_margin{0, 530, 896, 1823};
    int late_move_pruning_move_count = 12;
    int null_move_depth_divisor = 5;
    int null_move_surplus_per_ply = 199;
    int singular_margin_divisor = 50;

    double lmr_quiet_offset = 1.2182;
    double lmr_capture_offset = 0.6986;
    double lmr_quiet_divisor = 2.3578;
    double lmr_capture_divisor = 3.3958;
    double lmr_pv_scale = 0.7063;
    double lmr_killer_scale = 0.7862;
    int capture_lmr_history_divisor = 8192;
    double capture_lmr_max_adjustment = 0.9655;

    int qcapture_margin = 412;
    int capture_victim_weight = 7;
    int capture_history_divisor = 16;
    int capture_learning_rate = 16;
    int capture_depth_squared_limit = 127;
    int aspiration_initial_window = 54;
    material::Values piece_values = material::piece_values;
    int tempo_bonus = 28;
};

inline constexpr Parameters default_parameters{};

// One configuration per process. Change tuning values only while search is idle,
// then clear search heuristics and the transposition table before searching again.
#if LATRUNCULI_TUNING
inline Parameters parameters = default_parameters;

// Unknown names return false. Invalid values throw without changing the settings.
bool set_parameter(Parameters&, std::string_view name, std::string_view value);
bool valid_parameters(const Parameters&) noexcept;
// UCI option declarations and SPSA metadata.
std::string parameter_declarations();
void export_parameters(std::ostream&);
#else
inline constexpr const Parameters& parameters = default_parameters;
#endif

} // namespace search
