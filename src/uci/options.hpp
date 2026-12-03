#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/constants.hpp"

namespace uci {

enum class OptionId {
    Hash,
    Threads,
    Ponder,
    ClearHash,
};

struct Options {
    static constexpr int default_threads = 1;

    int hash = engine::default_hash_mb;
    int threads = default_threads;
    bool ponder = false;

    // Invalid or missing values throw without changing the settings.
    OptionId set(std::string_view name, std::optional<std::string_view> value);
};

// Fixed defaults and limits, including search parameters in tuning builds.
std::string option_declarations();

} // namespace uci
