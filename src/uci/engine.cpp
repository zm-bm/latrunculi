#include "uci/engine.hpp"

#include <algorithm>
#include <charconv>
#include <concepts>
#include <format>
#include <istream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

#include "board/board.hpp"
#include "board/notation.hpp"
#include "core/move.hpp"
#include "eval/evaluation.hpp"
#include "eval/network.hpp"
#include "movegen/moves.hpp"
#include "movegen/perft.hpp"
#include "search/parameters.hpp"

namespace uci {

namespace {

std::vector<std::string> tokenize(std::istream& stream) {
    std::vector<std::string> tokens;
    std::string token;

    while (stream >> token)
        tokens.push_back(token);

    return tokens;
}

template <std::integral T>
std::optional<T> parse_integer_token(std::string_view token) {
    if (token.starts_with('+')) {
        token.remove_prefix(1);
        if (token.empty() || token.starts_with('+') || token.starts_with('-'))
            return std::nullopt;
    }

    T value{};
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
    if (ec != std::errc{} || ptr != token.data() + token.size())
        return std::nullopt;
    return value;
}

} // namespace

Engine::Engine(std::ostream& output, std::ostream& diagnostics, std::istream& input)
    : input(input),
      writer(output, diagnostics),
      thread_pool(options.threads, writer) {}

void Engine::loop() {
    std::string line;
    while (std::getline(input, line)) {
        if (!execute(line))
            break;
    }
}

bool Engine::execute(const std::string& line) noexcept {
    try {
        std::istringstream stream{line};
        for (std::string command; stream >> command;) {
            if (command == "uci")
                writer.identify();
            else if (command == "debug")
                debug(stream);
            else if (command == "isready")
                writer.ready();
            else if (command == "setoption")
                set_option(stream);
            else if (command == "ucinewgame")
                new_game();
            else if (command == "position")
                set_position(stream);
            else if (command == "go")
                go(stream);
            else if (command == "stop")
                thread_pool.request_stop();
            else if (command == "ponderhit")
                thread_pool.leave_pondering();
            else if (command == "register")
                return true;
            else if (command == "quit" || command == "exit")
                return false;
            else if (command == "help") {
                require_idle("run console command");
                writer.help();
            } else if (command == "board" || command == "d")
                display_board();
            else if (command == "eval")
                evaluate();
            else if (command == "move")
                move(stream);
            else if (command == "moves")
                moves();
            else if (command == "perft")
                perft(stream);
            else
                continue;

            // Ignore unknown prefixes, but never redispatch a recognized command's payload.
            return true;
        }
    } catch (const std::exception& e) {
        writer.info_string("error: " + std::string(e.what()));
    } catch (...) {
        writer.info_string("unknown error occurred");
    }
    return true;
}

void Engine::debug(std::istream& stream) {
    std::string value;
    stream >> value;
    if (value == "on") {
        debug_mode = true;
        writer.info_string("debug mode enabled");
    } else if (value == "off") {
        debug_mode = false;
        writer.info_string("debug mode disabled");
    } else {
        throw std::runtime_error("invalid debug value: " + value);
    }
}

void Engine::set_option(std::istream& stream) {
    require_idle("set option");
    std::string token;
    while (stream >> token && token != "name") {
    }

    std::string name;
    while (stream >> token && token != "value") {
        if (!name.empty())
            name += ' ';
        name += token;
    }
    if (name.empty())
        throw std::runtime_error("missing option name");

    std::optional<std::string> value_text;
    if (token == "value") {
        value_text.emplace();
        while (stream >> token) {
            if (!value_text->empty())
                *value_text += ' ';
            *value_text += token;
        }
    }
    const std::optional<std::string_view> value = value_text;
#if LATRUNCULI_TUNING
    auto candidate_parameters = search::parameters;
    if (search::set_parameter(candidate_parameters, name, value.value_or(std::string_view{}))) {
        if (!search::valid_parameters(candidate_parameters))
            throw std::invalid_argument("invalid search parameters");
        thread_pool.clear_search_state();
        search::parameters = candidate_parameters;
        return;
    }
#endif

    auto candidate = options;
    const OptionId option = candidate.set(name, value);
    apply_option_effect(option, candidate);
    options = candidate;
}

void Engine::new_game() {
    require_idle("start new game");

    // Do not carry search heuristics or TT entries across unrelated games.
    thread_pool.clear_search_state();
}

void Engine::set_position(std::istream& stream) {
    require_idle("set position");
    std::string token;
    while (stream >> token && token != "startpos" && token != "fen") {
    }

    std::string fen;
    if (token == "startpos") {
        fen = Board::start_fen;
        while (stream >> token && token != "moves") {
        }
    } else if (token == "fen") {
        while (stream >> token && token != "moves") {
            if (!fen.empty())
                fen += ' ';
            fen += token;
        }
    }

    Board candidate(fen);
    while (stream >> token) {
        auto move = parse_uci_move(candidate, token);
        if (move.is_null())
            throw std::runtime_error("invalid move in position command: " + token);
        candidate.make(move);
    }

    board = candidate;
    if (debug_mode)
        writer.info_string("debug position " + board.to_fen());
}

void Engine::go(std::istream& stream) {
    if (thread_pool.is_searching()) {
        writer.info_string("search already in progress");
        return;
    }

    const auto tokens = tokenize(stream);
    search::Limits limits;

    auto read_value = [&]<typename T>(size_t& index, std::optional<T>& target) {
        if (index + 1 >= tokens.size())
            return;

        auto value = parse_integer_token<T>(tokens[index + 1]);
        if (!value)
            return;

        target = *value;
        ++index;
    };

    auto read_time = [&](size_t& index, std::optional<Milliseconds>& target) {
        std::optional<Milliseconds::rep> value;
        read_value(index, value);
        if (value)
            target = Milliseconds{*value};
    };

    for (size_t i = 0; i < tokens.size(); ++i) {
        const std::string& token = tokens[i];

        if (token == "depth") {
            std::optional<int> value;
            read_value(i, value);
            if (value)
                limits.depth = *value;
        } else if (token == "movetime")
            read_time(i, limits.movetime);
        else if (token == "nodes")
            read_value(i, limits.nodes);
        else if (token == "wtime")
            read_time(i, limits.wtime);
        else if (token == "btime")
            read_time(i, limits.btime);
        else if (token == "winc")
            read_time(i, limits.winc);
        else if (token == "binc")
            read_time(i, limits.binc);
        else if (token == "movestogo")
            read_value(i, limits.movestogo);
        else if (token == "searchmoves") {
            // By convention, searchmoves is terminal and owns the rest of the line.
            if (i + 1 == tokens.size())
                throw std::runtime_error("missing searchmoves");
            for (++i; i < tokens.size(); ++i) {
                const Move move = parse_uci_move(board, tokens[i]);
                if (move.is_null())
                    throw std::runtime_error("invalid searchmove: " + tokens[i]);
                if (std::find(limits.root_moves.begin(), limits.root_moves.end(), move)
                    == limits.root_moves.end())
                    limits.root_moves.push_back(move);
            }
            break;
        } else if (token == "ponder") {
            limits.ponder = true;
        } else if (token == "infinite") {
            limits.infinite = true;
        } else if (token == "mate") {
            read_value(i, limits.mate);
        }
    }

    thread_pool.start_search(board, std::move(limits));
}

void Engine::display_board() {
    require_idle("run console command");
    writer.diagnostic_line(std::format("{}", board));
}

void Engine::evaluate() {
    require_idle("run console command");
    const auto raw = eval::raw(board.neural_state(), board.side_to_move());
    writer.diagnostic_line(std::format(
        "HalfKP {} backend {} raw {} static score {}",
        eval::network_sha256,
        eval::backend_name(),
        raw,
        eval::adapt(raw)));
}

void Engine::perft(std::istream& stream) {
    require_idle("run console command");
    int depth;

    if (stream >> depth) {
        writer.diagnostic_text(movegen::format_perft_result(movegen::perft_root(board, depth)));
    }
}

void Engine::move(std::istream& stream) {
    require_idle("run console command");
    std::string token;
    stream >> token;

    if (token == "undo") {
        unmake_board_move();
    } else {
        auto move = parse_uci_move(board, token);
        if (move.is_null()) {
            writer.info_string("invalid move: " + token);
        } else {
            board.make(move);
        }
    }
}

void Engine::moves() {
    require_idle("run console command");
    movegen::UnscoredMoves moves(board);
    for (Move move = moves.next(); !move.is_null(); move = moves.next())
        writer.diagnostic_line(move.str());
}

void Engine::unmake_board_move() {
    if (!board.can_unmake())
        throw std::runtime_error("no move to undo");

    board.unmake();
}

void Engine::apply_option_effect(OptionId option, const Options& candidate) {
    switch (option) {
        case OptionId::Hash:      thread_pool.resize_hash(candidate.hash); break;
        case OptionId::Threads:   thread_pool.resize(candidate.threads); break;
        case OptionId::Ponder:    break;
        case OptionId::ClearHash: thread_pool.clear_hash(); break;
    }
}

void Engine::require_idle(std::string_view action) const {
    // Active searches retain their original board and configuration until completion.
    // Lifecycle-safe protocol commands are handled without this guard.
    if (thread_pool.is_searching())
        throw std::runtime_error("cannot " + std::string(action) + " while search is in progress");
}

} // namespace uci
