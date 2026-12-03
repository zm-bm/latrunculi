#include "uci/options.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>
#include <stdexcept>

#include "search/parameters.hpp"

namespace uci {

namespace {

struct SpinDefinition {
    std::string_view name;
    OptionId id;
    int Options::* member;
    int minimum;
    int maximum;
};

constexpr Options DefaultOptions{};
constexpr SpinDefinition HashOption{"Hash", OptionId::Hash, &Options::hash, 1, 2048};
constexpr SpinDefinition ThreadsOption{"Threads", OptionId::Threads, &Options::threads, 1, 64};

bool same_name(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) {
        return std::tolower(x) == std::tolower(y);
    });
}

int parse_spin(std::string_view text, const SpinDefinition& option) {
    if (text.empty())
        throw std::invalid_argument("Invalid integer value");
    int value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error == std::errc::result_out_of_range)
        throw std::out_of_range("Integer value out of range");
    if (error != std::errc{} || end != text.data() + text.size())
        throw std::invalid_argument("Invalid integer value");
    if (value < option.minimum || value > option.maximum)
        throw std::out_of_range("Value out of range");
    return value;
}

bool parse_check(std::string_view text) {
    if (same_name(text, "true") || same_name(text, "on"))
        return true;
    if (same_name(text, "false") || same_name(text, "off"))
        return false;
    throw std::invalid_argument("Invalid boolean value");
}

std::string format_spin_option(const SpinDefinition& option) {
    return std::format(
        "option name {} type spin default {} min {} max {}\n",
        option.name,
        DefaultOptions.*option.member,
        option.minimum,
        option.maximum);
}

} // namespace

OptionId Options::set(std::string_view name, std::optional<std::string_view> value) {
    auto require_value = [&] {
        if (!value)
            throw std::invalid_argument(std::format("{} requires a value", name));
        return *value;
    };

    for (const auto& option : {HashOption, ThreadsOption}) {
        if (same_name(name, option.name)) {
            this->*option.member = parse_spin(require_value(), option);
            return option.id;
        }
    }
    if (same_name(name, "Ponder")) {
        ponder = parse_check(require_value());
        return OptionId::Ponder;
    }
    if (same_name(name, "Clear Hash")) {
        if (value)
            throw std::invalid_argument("Clear Hash does not take a value");
        return OptionId::ClearHash;
    }
    throw std::invalid_argument(std::format("Unknown UCI option: {}", name));
}

std::string option_declarations() {
    std::string result = format_spin_option(HashOption);
    result += "option name Clear Hash type button\n";
    result += format_spin_option(ThreadsOption);
    result += std::format("option name Ponder type check default {}\n", DefaultOptions.ponder);
#if LATRUNCULI_TUNING
    result += search::parameter_declarations();
#endif
    return result;
}

} // namespace uci
