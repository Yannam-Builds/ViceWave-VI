#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

// Serializes download-related disk work away from the game script.
namespace download_io {
inline std::mutex lock;
inline std::condition_variable wake;
inline std::deque<std::function<void()>> work;
inline std::thread worker;
inline bool stopping = false;

inline bool post(std::function<void()> task) {
    std::lock_guard<std::mutex> guard(lock);
    if (stopping || work.size() >= 128) return false;
    if (!worker.joinable()) {
        try {
            worker = std::thread([] {
                for (;;) {
                    std::function<void()> next;
                    {
                        std::unique_lock<std::mutex> held(lock);
                        wake.wait(held, [] { return stopping || !work.empty(); });
                        if (stopping && work.empty()) return;
                        next = std::move(work.front());
                        work.pop_front();
                    }
                    try { next(); } catch (...) {}
                }
            });
        } catch (...) { return false; }
    }
    work.push_back(std::move(task));
    wake.notify_one();
    return true;
}

// Called before the ASI is unloaded, so no task can execute its code afterward.
inline void stop() {
    {
        std::lock_guard<std::mutex> guard(lock);
        stopping = true;
    }
    wake.notify_one();
    if (worker.joinable()) worker.join();
    std::lock_guard<std::mutex> guard(lock);
    work.clear();
    stopping = false;
}
}