#include "search/parameters.hpp"

#if LATRUNCULI_TUNING

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <ostream>
#include <stdexcept>
#include <type_traits>

namespace search {
namespace {

template <typename Value>
struct Definition {
    std::string_view name;
    Value default_value;
    Value minimum;
    Value maximum;
    Value& (*access)(Parameters&);
};

template <typename Value>
constexpr Definition<Value>
define(std::string_view name, Value low, Value high, Value& (*access)(Parameters&)) {
    auto defaults = default_parameters;
    return {name, access(defaults), low, high, access};
}

template <auto Member, typename Value>
constexpr Definition<Value> define(std::string_view name, Value low, Value high) {
    return define<Value>(name, low, high, [](Parameters& p) -> Value& { return p.*Member; });
}

template <typename Value>
constexpr bool in_bounds(const Definition<Value>& definition, Value value) noexcept {
    return std::isfinite(value) && value >= definition.minimum && value <= definition.maximum;
}

// Engine limits protect arithmetic and fixed SEE attacker order. Campaigns may narrow them.
constexpr Definition<int> IntegerDefinitions[] = {
    define<&Parameters::tempo_bonus>("TempoBonus", -30000, 30000),
    define<int>("FutilityMargin1",
                0,
                30000,
                [](Parameters& p) -> int& { return p.futility_margin[1]; }),
    define<int>("FutilityMargin2",
                0,
                30000,
                [](Parameters& p) -> int& { return p.futility_margin[2]; }),
    define<int>("FutilityMargin3",
                0,
                30000,
                [](Parameters& p) -> int& { return p.futility_margin[3]; }),
    define<int>("RazorMargin1", 0, 30000, [](Parameters& p) -> int& { return p.razor_margin[1]; }),
    define<int>("RazorMargin2", 0, 30000, [](Parameters& p) -> int& { return p.razor_margin[2]; }),
    define<int>("RazorMargin3", 0, 30000, [](Parameters& p) -> int& { return p.razor_margin[3]; }),
    define<&Parameters::late_move_pruning_move_count>("LateMovePruningMoveCount", 2, 64),
    define<&Parameters::null_move_depth_divisor>("NullMoveDepthDivisor", 1, 64),
    define<&Parameters::null_move_surplus_per_ply>("NullMoveSurplusPerPly", 1, 30000),
    define<&Parameters::singular_margin_divisor>("SingularMarginDivisor", 1, 1000),
    define<&Parameters::capture_lmr_history_divisor>("CaptureLmrHistoryDivisor", 1024, 32768),
    define<&Parameters::qcapture_margin>("QCaptureMargin", 0, 30000),
    define<&Parameters::capture_victim_weight>("CaptureVictimWeight", 1, 32),
    define<&Parameters::capture_history_divisor>("CaptureHistoryDivisor", 1, 256),
    define<&Parameters::capture_learning_rate>("CaptureLearningRate", 1, 128),
    define<&Parameters::capture_depth_squared_limit>("CaptureDepthSquaredLimit", 1, 512),
    define<&Parameters::aspiration_initial_window>("AspirationInitialWindow", 2, 10000),
    define<int>("KnightValue",
                250,
                375,
                [](Parameters& p) -> int& { return p.piece_values[KNIGHT]; }),
    define<int>("BishopValue",
                375,
                500,
                [](Parameters& p) -> int& { return p.piece_values[BISHOP]; }),
    define<int>("RookValue", 500, 900, [](Parameters& p) -> int& { return p.piece_values[ROOK]; }),
    define<int>("QueenValue",
                900,
                1600,
                [](Parameters& p) -> int& { return p.piece_values[QUEEN]; }),
};

constexpr Definition<double> RealDefinitions[] = {
    define<&Parameters::lmr_quiet_offset>("LmrQuietOffset", 0.0, 4.0),
    define<&Parameters::lmr_capture_offset>("LmrCaptureOffset", 0.0, 4.0),
    define<&Parameters::lmr_quiet_divisor>("LmrQuietDivisor", 0.5, 10.0),
    define<&Parameters::lmr_capture_divisor>("LmrCaptureDivisor", 0.5, 10.0),
    define<&Parameters::lmr_pv_scale>("LmrPvScale", 0.1, 1.5),
    define<&Parameters::lmr_killer_scale>("LmrKillerScale", 0.1, 1.5),
    define<&Parameters::capture_lmr_max_adjustment>("CaptureLmrMaxAdjustment", 0.0, 2.0),
};

static_assert(std::ranges::all_of(IntegerDefinitions,
                                  [](const auto& definition) {
                                      return in_bounds(definition, definition.default_value);
                                  }),
              "Integer parameter defaults must be finite and within their declared bounds");
static_assert(std::ranges::all_of(RealDefinitions,
                                  [](const auto& definition) {
                                      return in_bounds(definition, definition.default_value);
                                  }),
              "Real parameter defaults must be finite and within their declared bounds");

bool same_name(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) {
        return std::tolower(x) == std::tolower(y);
    });
}

template <typename Value, std::size_t Size>
bool set_from(Parameters& parameters,
              std::string_view name,
              std::string_view text,
              const Definition<Value> (&definitions)[Size]) {
    for (const auto& definition : definitions) {
        if (!same_name(name, definition.name))
            continue;
        if (text.empty())
            throw std::invalid_argument("Invalid numeric tuning value");
        Value value{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc{} || end != text.data() + text.size())
            throw std::invalid_argument("Invalid numeric tuning value");
        if (!in_bounds(definition, value))
            throw std::out_of_range("Tuning value out of range");
        definition.access(parameters) = value;
        return true;
    }
    return false;
}

template <typename Value, std::size_t Size>
bool valid_values(Parameters& parameters, const Definition<Value> (&definitions)[Size]) noexcept {
    for (const auto& definition : definitions)
        if (!in_bounds(definition, definition.access(parameters)))
            return false;
    return true;
}

template <typename Value, std::size_t Size>
void append_options(std::string& output, const Definition<Value> (&definitions)[Size]) {
    for (const auto& definition : definitions) {
        if constexpr (std::is_integral_v<Value>)
            output += std::format(
                "option name {} type spin default {} min {} max {}\n",
                definition.name,
                definition.default_value,
                definition.minimum,
                definition.maximum);
        else
            // UCI spin options only support integers; fractional values use string options.
            output += std::format("option name {} type string default {}\n",
                                  definition.name,
                                  definition.default_value);
    }
}

template <typename Value, std::size_t Size>
void export_values(std::ostream& output,
                   bool& first,
                   const Definition<Value> (&definitions)[Size]) {
    for (const auto& definition : definitions) {
        if (!first)
            output << ',';
        first = false;
        output << std::format(
            "{{\"name\":\"{}\",\"type\":\"{}\",\"default\":{},\"min\":{},\"max\":{}}}",
            definition.name,
            std::is_integral_v<Value> ? "int" : "float",
            definition.default_value,
            definition.minimum,
            definition.maximum);
    }
}
} // namespace

bool set_parameter(Parameters& parameters, std::string_view name, std::string_view value) {
    return set_from(parameters, name, value, IntegerDefinitions)
        || set_from(parameters, name, value, RealDefinitions);
}

bool valid_parameters(const Parameters& parameters) noexcept {
    auto values = parameters;
    return valid_values(values, IntegerDefinitions)
        && valid_values(values, RealDefinitions)
        && values.piece_values[NO_PIECETYPE] == 0
        && values.piece_values[PAWN] == 100
        && values.piece_values[KING] == 0;
}

std::string parameter_declarations() {
    std::string result;
    append_options(result, IntegerDefinitions);
    append_options(result, RealDefinitions);
    return result;
}

void export_parameters(std::ostream& output) {
    output << "{\"format\":\"latrunculi.search-parameters.v1\",\"parameters\":[";
    bool first = true;
    export_values(output, first, IntegerDefinitions);
    export_values(output, first, RealDefinitions);
    output << "]}\n";
}

} // namespace search

#endif
