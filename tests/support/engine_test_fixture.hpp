#pragma once

#include <iostream>
#include <mutex>
#include <streambuf>
#include <string>
#include <string_view>

#include "board/board.hpp"
#include "search/thread_pool.hpp"
#include "search/tt.hpp"
#include "support/search_parameters.hpp"
#include "uci/engine.hpp"
#include "gtest/gtest.h"

// Snapshots may overlap writes; Writer still serializes the writers themselves.
// Reset the capture and stream state only while the engine is idle.
class CapturedOutput final : public std::ostream {
public:
    CapturedOutput()
        : std::ostream(nullptr) {
        rdbuf(&buffer);
    }

    std::string str() const { return buffer.str(); }
    void str(std::string_view value) { buffer.str(value); }

private:
    class Buffer final : public std::streambuf {
    public:
        std::string str() const {
            std::lock_guard lock(mutex);
            return text;
        }

        void str(std::string_view value) {
            std::lock_guard lock(mutex);
            text.assign(value);
        }

    protected:
        std::streamsize xsputn(const char* data, std::streamsize size) override {
            std::lock_guard lock(mutex);
            text.append(data, static_cast<std::size_t>(size));
            return size;
        }

        int_type overflow(int_type value) override {
            if (!traits_type::eq_int_type(value, traits_type::eof())) {
                std::lock_guard lock(mutex);
                text.push_back(traits_type::to_char_type(value));
            }
            return traits_type::not_eof(value);
        }

    private:
        mutable std::mutex mutex;
        std::string text;
    } buffer;
};

class EngineTest : public ::testing::Test {
protected:
#if LATRUNCULI_TUNING
    ScopedSearchParameters search_parameters;
#endif
    CapturedOutput output;
    uci::Engine engine{output, output, std::cin};

    void SetUp() override { search::tt.clear(); }

    bool execute(const std::string& command) { return engine.execute(command); }
    Board& board() { return engine.board; }
    search::ThreadPool& thread_pool() { return engine.thread_pool; }
    const uci::Options& options() const { return engine.options; }
};
