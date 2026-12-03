#include "uci/options.hpp"

#include <stdexcept>
#include <string>
#include <utility>

#include <gtest/gtest.h>

TEST(UciOptionsTest, SetUpdatesValuesAndReturnsOptionId) {
    uci::Options options;

    EXPECT_EQ(options.set("hash", "16"), uci::OptionId::Hash);
    EXPECT_EQ(options.set("THREADS", "2"), uci::OptionId::Threads);
    EXPECT_EQ(options.set("pOnDeR", "ON"), uci::OptionId::Ponder);
    EXPECT_EQ(options.set("clear hash", std::nullopt), uci::OptionId::ClearHash);

    EXPECT_EQ(options.hash, 16);
    EXPECT_EQ(options.threads, 2);
    EXPECT_TRUE(options.ponder);
    for (const auto& [value, expected] :
         {std::pair{"FALSE", false}, {"oFf", false}, {"true", true}, {"ON", true}}) {
        EXPECT_EQ(options.set("Ponder", value), uci::OptionId::Ponder);
        EXPECT_EQ(options.ponder, expected);
    }
}

TEST(UciOptionsTest, NumericOptionsRequireCompleteUnadornedIntegers) {
    uci::Options options;
    options.hash = 16;
    options.threads = 2;
    for (const auto name : {"Hash", "Threads"}) {
        SCOPED_TRACE(name);
        for (const auto value : {"", "+2", " 2", "2 ", "\t2", "2 extra", "2.0", "0x2", "2e0"}) {
            SCOPED_TRACE(value);
            EXPECT_THROW(options.set(name, value), std::invalid_argument);
            EXPECT_EQ(options.hash, 16);
            EXPECT_EQ(options.threads, 2);
        }
    }
}

TEST(UciOptionsTest, IntegerBoundsAndOverflowLeaveSettingsUnchanged) {
    struct Case {
        const char* name;
        int uci::Options::* member;
        int maximum;
    };
    for (const auto& test :
         {Case{"Hash", &uci::Options::hash, 2048}, Case{"Threads", &uci::Options::threads, 64}}) {
        SCOPED_TRACE(test.name);
        uci::Options options;
        options.set(test.name, "1");
        EXPECT_EQ(options.*test.member, 1);
        options.set(test.name, std::to_string(test.maximum));
        EXPECT_EQ(options.*test.member, test.maximum);
        for (const auto& value :
             {std::string{"0"},
              std::string{"-1"},
              std::to_string(test.maximum + 1),
              std::string{"999999999999999999999"}}) {
            SCOPED_TRACE(value);
            EXPECT_THROW(options.set(test.name, value), std::out_of_range);
            EXPECT_EQ(options.*test.member, test.maximum);
        }
    }
}

TEST(UciOptionsTest, RejectsMissingValuesInvalidBooleansAndUnknownNames) {
    uci::Options options;
    for (const auto name : {"Hash", "Threads", "Ponder"}) {
        SCOPED_TRACE(name);
        EXPECT_THROW(options.set(name, std::nullopt), std::invalid_argument);
    }
    for (const auto value : {"maybe", "", "1", "true extra"})
        EXPECT_THROW(options.set("Ponder", value), std::invalid_argument);
    for (const auto value : {std::optional<std::string_view>{}, {""}, {"2"}})
        EXPECT_THROW(options.set("Unknown", value), std::invalid_argument);
    EXPECT_THROW(options.set("Clear Hash", ""), std::invalid_argument);
    EXPECT_THROW(options.set("Clear Hash", "now"), std::invalid_argument);
    EXPECT_EQ(options.hash, engine::default_hash_mb);
    EXPECT_EQ(options.threads, uci::Options::default_threads);
    EXPECT_FALSE(options.ponder);
}

TEST(UciOptionsTest, DeclaresOrdinaryOptionsInProtocolOrder) {
    const std::string ordinary =
        "option name Hash type spin default 32 min 1 max 2048\n"
        "option name Clear Hash type button\n"
        "option name Threads type spin default 1 min 1 max 64\n"
        "option name Ponder type check default false\n";
#if LATRUNCULI_TUNING
    EXPECT_TRUE(uci::option_declarations().starts_with(ordinary));
#else
    EXPECT_EQ(uci::option_declarations(), ordinary);
#endif
}
