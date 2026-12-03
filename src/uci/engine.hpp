#pragma once

#include <iosfwd>
#include <string>
#include <string_view>

#include "board/board.hpp"
#include "search/thread_pool.hpp"
#include "uci/options.hpp"
#include "uci/writer.hpp"

class EngineTest;

namespace uci {

class Engine {
public:
    Engine() = delete;
    Engine(std::ostream& output, std::ostream& diagnostics, std::istream& input);
    void loop();

private:
    bool execute(const std::string&) noexcept;
    // Command argument handling.
    void debug(std::istream& stream);
    void set_option(std::istream& stream);
    void new_game();
    void set_position(std::istream& stream);
    void go(std::istream& stream);

    // Console extensions.
    void display_board();
    void evaluate();
    void perft(std::istream& stream);
    void move(std::istream& stream);
    void moves();
    void unmake_board_move();

    // Option and search helpers
    void apply_option_effect(OptionId option, const Options& candidate);
    void require_idle(std::string_view action) const;

    std::istream& input;
    Writer writer;
    Options options;
    bool debug_mode{false};
    Board board;
    search::ThreadPool thread_pool;

    friend class ::EngineTest;
};

} // namespace uci
