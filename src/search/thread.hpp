#pragma once

#include <condition_variable>
#include <mutex>
#include <thread>

#include "search/worker.hpp"

class SearchThreadTestAccess;

namespace search {

class ThreadPool;

// Native thread wrapper. Owns a Worker and OS thread.
class Thread {
public:
    Thread() = delete;
    ~Thread();
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;
    Thread(Thread&&) = delete;
    Thread& operator=(Thread&&) = delete;

private:
    Thread(int id, ThreadPool& pool);

    // ThreadPool-facing lifecycle.
    void request_stop();
    void wait_for_idle();
    bool is_searching() const;

    Worker worker;

    // Parked thread state. Guarded by state_mutex.
    mutable std::mutex state_mutex;
    std::condition_variable state_cv;
    bool shutdown_requested{false};
    bool searching{false};

    std::thread native_thread;

    // Internal state transitions.
    void idle_loop();
    void configure_search(const Board& root_board, const Limits& limits, TimePoint start_time);
    void wake_for_search();

    friend class ThreadPool;
    friend class ::SearchThreadTestAccess;
};

} // namespace search
