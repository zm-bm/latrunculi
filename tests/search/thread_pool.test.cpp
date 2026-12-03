#include "search/thread_pool.hpp"

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#include "board/board.hpp"
#include "board/notation.hpp"
#include "search/limits.hpp"
#include "search/tt.hpp"
#include "support/board_fixtures.hpp"
#include "support/board_snapshot.hpp"
#include "support/search_reporter.hpp"
#include "support/search_test_access.hpp"
#include "support/search_thread_test_access.hpp"

namespace search {

namespace {

constexpr int THREAD_COUNT = 4;
constexpr auto progress_timeout = std::chrono::seconds(10);

RootLine completed_root_line(Move move, Score value, int depth) {
    RootLine line{.root_move = move, .value = value, .depth = depth, .completed = true};
    line.pv.update(move, PV{});
    return line;
}

void expect_legal_pv(const Board& root, const RootLine& line) {
    if (!line.usable_root_move()) {
        EXPECT_TRUE(line.pv.empty());
        return;
    }

    ASSERT_FALSE(line.pv.empty());
    EXPECT_EQ(line.pv.front(), line.root_move);
    Board position(root);
    for (int i = 0; i < line.pv.size(); ++i) {
        const Move move = line.pv.move_at(i);
        SCOPED_TRACE(i);
        ASSERT_FALSE(move.is_null());
        ASSERT_TRUE(position.is_legal_move(move)) << move.str() << " in " << position.to_fen();
        position.make(move);
    }
}

class GatedSearchReporter final : public Reporter {
public:
    explicit GatedSearchReporter(std::chrono::milliseconds timeout = progress_timeout)
        : gate_timeout(timeout) {}

    bool wait_for_best_move(std::chrono::milliseconds timeout = progress_timeout) {
        return best_move_observed.try_acquire_for(timeout);
    }

    void release_best_move() {
        if (!released.exchange(true))
            best_move_released.release();
    }

    int best_move_count() const { return reported_best_moves.load(); }
    bool gate_timed_out() const { return timed_out.load(); }

    void report_progress(const RootLine&, NodeCount, Milliseconds) override {}

    void report_best_move(Move) override {
        reported_best_moves.fetch_add(1);
        if (!gated_best_move) {
            gated_best_move = true;
            best_move_observed.release();
            if (!best_move_released.try_acquire_for(gate_timeout))
                timed_out.store(true);
        }
    }

    void report_diagnostic(std::string_view) override {}

private:
    const std::chrono::milliseconds gate_timeout;
    std::binary_semaphore best_move_observed{0};
    std::binary_semaphore best_move_released{0};
    std::atomic<int> reported_best_moves{0};
    std::atomic<bool> released{false};
    std::atomic<bool> timed_out{false};
    bool gated_best_move{false};
};

struct ReleaseBestMoveOnExit {
    GatedSearchReporter& reporter;
    ~ReleaseBestMoveOnExit() { reporter.release_best_move(); }
};

class SearchThreadPoolTest : public ::testing::Test {
protected:
    RecordingSearchReporter reporter;
    ThreadPool pool{THREAD_COUNT, reporter};
    Board board{board_test::fen::start};
    Limits options;

    NodeCount nodes_searched() const { return pool.nodes_searched(); }

    bool wait_for_nodes(std::chrono::milliseconds timeout = progress_timeout) {
        auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline) {
            if (nodes_searched() > 0)
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return nodes_searched() > 0;
    }

    void SetUp() override { tt.clear(); }

    int best_move_count() const { return static_cast<int>(reporter.best_moves.size()); }
};

} // namespace

TEST_F(SearchThreadPoolTest, ReportsLegalPvsAndMatchingFinalMove) {
    struct Case {
        const char* fen;
        std::string_view root_move{};
        std::optional<NodeCount> nodes{};
    };
    const Case cases[]{
        {board_test::fen::start},
        {board_test::fen::perft_position_2},
        {board_test::fen::check_evasion},
        {board_test::fen::castling, "e1g1"},
        {board_test::fen::castling, "e1c1"},
        {board_test::fen::en_passant_d6_with_clocks, "e5d6"},
        {board_test::fen::promotion_options, "a7a8q"},
        {board_test::fen::capture_promotion, "a7b8q"},
        {board_test::fen::stalemate},
        {"7k/6Q1/6K1/8/8/8/8/8 b - - 0 1"},
        {board_test::fen::start, {}, 0},
        {board_test::fen::start, {}, 100},
    };

    for (size_t count : {1U, 4U}) {
        SCOPED_TRACE(count);
        pool.resize(count);
        for (const auto& test_case : cases) {
            SCOPED_TRACE(test_case.fen);
            SCOPED_TRACE(test_case.root_move);
            SCOPED_TRACE(test_case.nodes.value_or(~NodeCount{0}));
            board.load_fen(test_case.fen);
            options = Limits{};
            options.depth = 4;
            options.nodes = test_case.nodes;
            if (!test_case.root_move.empty()) {
                const Move move = parse_uci_move(board, test_case.root_move);
                ASSERT_FALSE(move.is_null());
                options.root_moves = {move};
            }
            pool.clear_search_state();
            reporter.clear();
            pool.start_search(board, options);
            pool.wait();

            ASSERT_EQ(best_move_count(), 1);
            ASSERT_FALSE(reporter.progress.empty());
            for (const auto& line : reporter.progress)
                ASSERT_NO_FATAL_FAILURE(expect_legal_pv(board, line));
            EXPECT_EQ(reporter.progress.back().root_move, reporter.best_moves.front());
            if (!test_case.root_move.empty()) {
                EXPECT_EQ(reporter.best_moves.front().str(), test_case.root_move);
            }
            if (!reporter.best_moves.front().is_null()) {
                EXPECT_TRUE(board.is_legal_move(reporter.best_moves.front()));
            }

            for (size_t i = 0; i < pool.thread_count(); ++i) {
                const auto& result =
                    SearchTestAccess::accepted_result(SearchThreadTestAccess::worker(pool, i));
                ASSERT_NO_FATAL_FAILURE(expect_legal_pv(board, result));
            }
        }
    }
}

TEST_F(SearchThreadPoolTest, NormalizesEveryWorkersLimitsWithoutChangingRequest) {
    options.movetime = Milliseconds{-50};
    options.wtime = Milliseconds{-1};
    options.btime = Milliseconds{-2};
    options.winc = Milliseconds{-3};
    options.binc = Milliseconds{-4};
    options.movestogo = 0;
    options.mate = 0;
    options.nodes = 0;
    options.root_moves = {Move(E2, E4)};

    for (int depth : {-3, 999}) {
        SCOPED_TRACE(depth);
        options.depth = depth;
        pool.start_search(board, options);
        pool.wait();

        EXPECT_EQ(options.depth, depth);
        EXPECT_EQ(options.movetime, Milliseconds{-50});
        EXPECT_EQ(options.wtime, Milliseconds{-1});
        EXPECT_EQ(options.btime, Milliseconds{-2});
        EXPECT_EQ(options.winc, Milliseconds{-3});
        EXPECT_EQ(options.binc, Milliseconds{-4});
        EXPECT_EQ(options.movestogo, 0);
        EXPECT_EQ(options.mate, 0);
        EXPECT_EQ(options.nodes, 0U);
        EXPECT_EQ(options.root_moves, std::vector{Move(E2, E4)});
        for (size_t i = 0; i < pool.thread_count(); ++i) {
            SCOPED_TRACE(i);
            const auto& limits = SearchTestAccess::limits(SearchThreadTestAccess::worker(pool, i));
            EXPECT_EQ(limits.depth, depth < 1 ? 1 : Limits::max_depth);
            EXPECT_EQ(limits.movetime, Milliseconds{1});
            EXPECT_EQ(limits.wtime, Milliseconds{0});
            EXPECT_EQ(limits.btime, Milliseconds{0});
            EXPECT_EQ(limits.winc, Milliseconds{0});
            EXPECT_EQ(limits.binc, Milliseconds{0});
            EXPECT_EQ(limits.movestogo, 1);
            EXPECT_EQ(limits.mate, 1);
            EXPECT_EQ(limits.nodes, 0U);
            EXPECT_EQ(limits.root_moves, options.root_moves);
        }
    }
}

TEST_F(SearchThreadPoolTest, WorkersOwnTheirSearchLimits) {
    const Move selected(E2, E4);
    options.depth = 1;
    options.root_moves = {selected};
    pool.start_search(board, options);

    options.depth = 2;
    options.root_moves = {Move(D2, D4)};
    pool.wait();

    ASSERT_EQ(best_move_count(), 1);
    EXPECT_EQ(reporter.best_moves.front(), selected);
    for (size_t i = 0; i < pool.thread_count(); ++i) {
        const auto& limits = SearchTestAccess::limits(SearchThreadTestAccess::worker(pool, i));
        EXPECT_EQ(limits.depth, 1);
        ASSERT_EQ(limits.root_moves.size(), 1U);
        EXPECT_EQ(limits.root_moves.front(), selected);
    }
}

TEST(SearchThreadPoolTransitionTest, ImmediateRestartAfterBestMovePublicationIsAccepted) {
    GatedSearchReporter reporter;
    ThreadPool pool{2, reporter};
    ReleaseBestMoveOnExit release_gate{reporter};
    Board board{board_test::fen::start};
    Limits limits;
    limits.depth = 1;
    tt.clear();

    pool.start_search(board, limits);
    const bool observed = reporter.wait_for_best_move();
    if (!observed) {
        reporter.release_best_move();
        pool.request_stop();
        pool.wait();
    }
    ASSERT_TRUE(observed);

    const bool publication_holds_state_lock = SearchThreadTestAccess::state_lock_is_held(pool);
    std::jthread next_search([&] { pool.start_search(board, limits); });

    reporter.release_best_move();
    next_search.join();
    pool.wait();

    EXPECT_TRUE(publication_holds_state_lock);
    EXPECT_EQ(reporter.best_move_count(), 2);
    EXPECT_FALSE(reporter.gate_timed_out());
}

TEST(GatedSearchReporterTest, MissingPublicationTimesOut) {
    GatedSearchReporter reporter;
    EXPECT_FALSE(reporter.wait_for_best_move(std::chrono::milliseconds(1)));
    EXPECT_EQ(reporter.best_move_count(), 0);
}

TEST(GatedSearchReporterTest, UnreleasedGateRecordsTimeout) {
    GatedSearchReporter reporter{std::chrono::milliseconds(1)};
    std::jthread publisher([&] { reporter.report_best_move(Move(E2, E4)); });
    publisher.join();

    EXPECT_TRUE(reporter.gate_timed_out());
    EXPECT_EQ(reporter.best_move_count(), 1);
}

TEST(GatedSearchReporterTest, ReleaseIsIdempotent) {
    GatedSearchReporter reporter;
    reporter.release_best_move();
    reporter.release_best_move();
    reporter.report_best_move(Move(E2, E4));

    EXPECT_FALSE(reporter.gate_timed_out());
    EXPECT_EQ(reporter.best_move_count(), 1);
}

TEST(GatedSearchReporterTest, EarlyReturnReleasesGateBeforePoolShutdown) {
    GatedSearchReporter reporter;
    const auto run = [&] {
        ThreadPool pool{2, reporter};
        ReleaseBestMoveOnExit release_gate{reporter};
        Limits limits;
        limits.depth = 1;
        tt.clear();

        pool.start_search(Board{board_test::fen::start}, limits);
        ASSERT_TRUE(reporter.wait_for_best_move());
        return;
    };
    run();

    EXPECT_FALSE(reporter.gate_timed_out());
    EXPECT_EQ(reporter.best_move_count(), 1);
}

#if LATRUNCULI_SEARCH_STATS
TEST_F(SearchThreadPoolTest, ReportsAggregatedSearchInstrumentation) {
    options.depth = 2;
    pool.start_search(board, options);
    pool.wait();

    ASSERT_EQ(reporter.diagnostics.size(), 1U);
    const std::string& diagnostic = reporter.diagnostics.front();
    EXPECT_NE(diagnostic.find("Aspiration:"), std::string::npos);
    EXPECT_NE(diagnostic.find("Pruning:"), std::string::npos);
    EXPECT_NE(diagnostic.find("QuietHistory:"), std::string::npos);
    EXPECT_NE(diagnostic.find("Nodes:"), std::string::npos);
}
#endif

TEST_F(SearchThreadPoolTest, MainWorkerCoordinatesHelperLifecycle) {
    options.infinite = true;
    pool.start_search(board, options);

    const auto helper_searched = [&] {
        for (size_t index = 1; index < pool.thread_count(); ++index)
            if (SearchThreadTestAccess::node_count(pool, index) > 0)
                return true;
        return false;
    };
    const auto deadline = std::chrono::steady_clock::now() + progress_timeout;
    while (!helper_searched() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));

    const bool progressed = helper_searched();
    pool.request_stop();
    pool.wait();

    EXPECT_TRUE(progressed);
    EXPECT_FALSE(pool.is_searching());
}

TEST_F(SearchThreadPoolTest, RequestStopCompletesActiveSearch) {
    options.infinite = true;
    EXPECT_FALSE(pool.is_searching());
    pool.start_search(board, options);
    EXPECT_TRUE(pool.is_searching());
    const bool progressed = wait_for_nodes();
    pool.request_stop();

    EXPECT_NO_THROW(pool.wait());
    EXPECT_TRUE(progressed);
    EXPECT_FALSE(pool.is_searching());
    EXPECT_EQ(best_move_count(), 1);
}

TEST_F(SearchThreadPoolTest, RequestStopImmediatelyAfterStartDoesNotDeadlock) {
    options.depth = 5;

    for (int iteration = 0; iteration < 3; ++iteration) {
        SCOPED_TRACE(iteration);
        reporter.clear();
        pool.start_search(board, options);
        pool.request_stop();
        EXPECT_NO_THROW(pool.wait());

        ASSERT_EQ(best_move_count(), 1);
        EXPECT_FALSE(reporter.best_moves.front().is_null());
        EXPECT_FALSE(pool.is_searching());
        EXPECT_EQ(tt.current_generation(), std::uint8_t(iteration + 1));
    }
}

TEST_F(SearchThreadPoolTest, RequestStopWhileIdleDoesNotPoisonNextSearch) {
    pool.request_stop();
    EXPECT_NO_THROW(pool.wait());

    options.depth = 1;
    pool.start_search(board, options);
    pool.wait();

    EXPECT_EQ(best_move_count(), 1);
}

TEST_F(SearchThreadPoolTest, DestructorStopsAndJoinsSearches) {
    for (const auto mode : {"ordinary", "infinite", "ponder"}) {
        SCOPED_TRACE(mode);
        options = Limits{};
        options.infinite = std::string_view(mode) == "infinite";
        options.ponder = std::string_view(mode) == "ponder";
        reporter.clear();
        {
            ThreadPool local_pool{THREAD_COUNT, reporter};
            local_pool.start_search(board, options);
        }
        EXPECT_EQ(best_move_count(), 1);
    }
}

TEST_F(SearchThreadPoolTest, NodeLimitedSearchUsesFreshThreadSafeNodeCounts) {
    options.depth = 5;
    options.nodes = 1;

    pool.start_search(board, options);
    pool.wait();

    EXPECT_EQ(best_move_count(), 1);
    ASSERT_TRUE(options.nodes.has_value());
    EXPECT_GE(nodes_searched(), *options.nodes);

    for (size_t index = 0; index < pool.thread_count(); ++index) {
        Thread& thread = SearchThreadTestAccess::thread(pool, index);
        SearchThreadTestAccess::configure_search(thread, board, options);
        EXPECT_EQ(SearchThreadTestAccess::node_count(thread), 0);
    }
}

TEST_F(SearchThreadPoolTest, RepeatedSearchesPublishOnceAndAggregateFreshNodes) {
    options.depth = 1;
    EXPECT_EQ(tt.current_generation(), 0);
    for (int iteration = 1; iteration <= 2; ++iteration) {
        SCOPED_TRACE(iteration);
        pool.start_search(board, options);
        pool.wait();
        EXPECT_EQ(best_move_count(), iteration);
        EXPECT_EQ(tt.current_generation(), iteration);

        NodeCount worker_nodes = 0;
        for (size_t index = 0; index < pool.thread_count(); ++index)
            worker_nodes += SearchThreadTestAccess::node_count(pool, index);
        EXPECT_GT(nodes_searched(), 0U);
        EXPECT_EQ(nodes_searched(), worker_nodes);
    }
}

TEST_F(SearchThreadPoolTest, ClearsHistoriesAndHashTogether) {
    const Move move{E2, E4};
    tt.store(tt.probe(board.tt_key(), 0), move, 42, 3, TTBound::Exact);
    for (size_t i = 0; i < pool.thread_count(); ++i) {
        auto& history = SearchTestAccess::history(SearchThreadTestAccess::worker(pool, i));
        history.update_quiet(history.context_for(board, 0), board, move, 100);
    }
    pool.clear_search_state();
    EXPECT_FALSE(tt.probe(board.tt_key(), 0).record);
    for (size_t i = 0; i < pool.thread_count(); ++i) {
        const auto& history = SearchTestAccess::history(SearchThreadTestAccess::worker(pool, i));
        EXPECT_EQ(history.base_quiet_score(WHITE, move), 0);
    }
}

TEST_F(SearchThreadPoolTest, HashMaintenancePreservesHistories) {
    const Move move{E2, E4};
    std::vector<int> scores;
    for (size_t i = 0; i < pool.thread_count(); ++i) {
        auto& history = SearchTestAccess::history(SearchThreadTestAccess::worker(pool, i));
        history.update_quiet(history.context_for(board, 0), board, move, 100);
        scores.push_back(history.base_quiet_score(WHITE, move));
        ASSERT_NE(scores.back(), 0);
    }

    tt.store(tt.probe(board.tt_key(), 0), move, 42, 3, TTBound::Exact);
    tt.advance_generation();
    pool.clear_hash();
    EXPECT_FALSE(tt.probe(board.tt_key(), 0).record);
    EXPECT_EQ(tt.current_generation(), 0);

    // Resizing to the current capacity must still discard entries.
    for (int attempt = 0; attempt < 2; ++attempt) {
        tt.store(tt.probe(board.tt_key(), 0), move, 42, 3, TTBound::Exact);
        tt.advance_generation();
        pool.resize_hash(2);
        EXPECT_EQ(tt.capacity_mb(), 2U);
        EXPECT_FALSE(tt.probe(board.tt_key(), 0).record);
        EXPECT_EQ(tt.current_generation(), 0);
    }

    for (size_t i = 0; i < pool.thread_count(); ++i) {
        const auto& history = SearchTestAccess::history(SearchThreadTestAccess::worker(pool, i));
        EXPECT_EQ(history.base_quiet_score(WHITE, move), scores[i]);
    }
}

TEST_F(SearchThreadPoolTest, ResizeGrowsAndShrinksIdlePool) {
    options.depth = 1;

    EXPECT_THROW(pool.resize(std::numeric_limits<size_t>::max()), std::length_error);
    EXPECT_EQ(pool.thread_count(), THREAD_COUNT);

    for (const size_t count : {size_t{THREAD_COUNT + 2}, size_t{1}}) {
        SCOPED_TRACE(count);
        pool.resize(count);
        EXPECT_EQ(pool.thread_count(), count);
        for (int iteration = 0; iteration < 2; ++iteration) {
            SCOPED_TRACE(iteration);
            reporter.clear();
            pool.start_search(board, options);
            pool.wait();

            ASSERT_EQ(best_move_count(), 1);
            ASSERT_FALSE(reporter.progress.empty());
            EXPECT_TRUE(reporter.progress.back().has_completed_depth());
            EXPECT_EQ(reporter.progress.back().root_move, reporter.best_moves.front());
            EXPECT_TRUE(board.is_legal_move(reporter.best_moves.front()));
        }
    }
}

TEST_F(SearchThreadPoolTest, SelectsByDepthValueAndMoveBits) {
    struct Case {
        std::string_view name;
        RootLine fallback;
        std::array<RootLine, 2> candidates;
        Move expected_move;
    };

    const std::array cases{
        Case{
            .name = "greater depth",
            .fallback = completed_root_line(Move(E2, E4), 50, 2),
            .candidates = {completed_root_line(Move(G1, F3), 0, 3),
                           completed_root_line(Move(D2, D4), 200, 1)},
            .expected_move = Move(G1, F3),
        },
        Case{
            .name = "greater value at equal depth",
            .fallback = completed_root_line(Move(E2, E4), 10, 3),
            .candidates = {completed_root_line(Move(G1, F3), 25, 3),
                           completed_root_line(Move(D2, D4), 20, 3)},
            .expected_move = Move(G1, F3),
        },
        Case{
            .name = "lower move bits at equal depth and value",
            .fallback = completed_root_line(Move(H2, H3), 10, 3),
            .candidates = {completed_root_line(Move(G2, G3), 10, 3),
                           completed_root_line(Move(A2, A3), 10, 3)},
            .expected_move = Move(A2, A3),
        },
    };

    for (const auto& tc : cases) {
        SCOPED_TRACE(tc.name);
        for (size_t i = 0; i < tc.candidates.size(); ++i) {
            auto& worker = SearchThreadTestAccess::worker(pool, i);
            SearchTestAccess::accepted_result(worker) = tc.candidates[i];
        }
        const RootLine selected = SearchThreadTestAccess::select_root_result(pool, tc.fallback);
        EXPECT_EQ(selected.root_move, tc.expected_move);
        ASSERT_NO_FATAL_FAILURE(expect_legal_pv(board, selected));
    }
}

TEST_F(SearchThreadPoolTest, PreservesFallbackWhenCandidatesAreUnusable) {
    const std::array candidates{
        RootLine{.root_move = Move(G1, F3), .value = 1000, .depth = 99, .completed = false},
        RootLine{.root_move = NULL_MOVE, .value = 1000, .depth = 99, .completed = true},
        RootLine{.root_move = Move(D2, D4), .value = 1000, .depth = 0, .completed = true},
    };

    for (size_t i = 0; i < candidates.size(); ++i) {
        auto& worker = SearchThreadTestAccess::worker(pool, i);
        SearchTestAccess::accepted_result(worker) = candidates[i];
    }

    const RootLine usable_fallback = completed_root_line(Move(E2, E4), 10, 2);
    EXPECT_EQ(SearchThreadTestAccess::select_root_result(pool, usable_fallback), usable_fallback);

    const RootLine unusable_fallback{
        .root_move = NULL_MOVE,
        .value = scores::draw,
        .depth = 1,
        .completed = true};
    EXPECT_EQ(SearchThreadTestAccess::select_root_result(pool, unusable_fallback),
              unusable_fallback);
}

TEST_F(SearchThreadPoolTest, WorkerBoardsRemainIndependentAcrossStopResetAndRepeatedSearches) {
    pool.resize(2);
    search::tt.resize(1);
    Board root;
    constexpr std::array positions = {
        Board::start_fen,
        "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1",
        "1r2k3/P7/8/8/8/8/7p/4K3 w - - 0 1"};
    for (int round = 0; round < 3; ++round) {
        root.load_fen(positions[round]);
        const auto before = board_test::snapshot_board(root);
        search::Limits limits;
        limits.depth = 3;
        limits.nodes = 10000;
        pool.start_search(root, limits);
        if (round == 1)
            pool.request_stop();
        pool.wait();
        board_test::expect_same_board_snapshot(root, before);
        for (int i = 0; i < 2; ++i) {
            auto& worker = SearchThreadTestAccess::worker(pool, i);
            const auto& board = SearchTestAccess::board(worker);
            EXPECT_EQ(board.to_fen(), root.to_fen());
            EXPECT_EQ(board.neural_state(), root.neural_state());
            EXPECT_EQ(board.neural_state(), eval::refresh(board));
        }
        pool.clear_search_state();
    }
}

} // namespace search
