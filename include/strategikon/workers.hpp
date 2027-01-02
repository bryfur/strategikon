#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace strategikon {
// One producer, non-throwing independent jobs. The calling thread also works.
// All jobs complete before run returns. Apply shared effects in index order
// afterwards so thread scheduling cannot change simulation results.
class Workers {
public:
    ~Workers() {
        { std::lock_guard lock(mutex_); quit_ = true; }
        wake_.notify_all();
        for (auto& t : crew_) t.join();
    }

    // The others are there from now on, and not when the first work comes: in a browser whoever starts a thread waits for the page.
    void stand(int threads) { while (int(crew_.size()) < threads - 1) crew_.emplace_back([this] { help(); }); }
    template<class Job> void run(std::size_t count, int threads, Job job) {
        if (!count) return;
        const auto hands = std::min(count, std::size_t(std::max(1, threads))) - 1;
        if (!hands) {
            for (std::size_t i = 0; i < count; ++i) job(i);
            return;
        }
        while (crew_.size() < hands) crew_.emplace_back([this] { help(); });
        std::atomic<std::size_t> next{0};
        auto work = [&] {
            for (std::size_t i; (i = next.fetch_add(1, std::memory_order_relaxed)) < count;) job(i);
        };
        {
            std::lock_guard lock(mutex_);
            work_ = work;
            ++round_;
            wanted_ = hands;
        }
        wake_.notify_all();
        work();
        std::unique_lock lock(mutex_);
        wanted_ = 0;
        rest_.wait(lock, [&] { return !busy_; });
        work_ = {};
    }
private:
    void help() {
        std::unique_lock lock(mutex_);
        for (std::size_t seen = 0;;) {
            wake_.wait(lock, [&] { return quit_ || (wanted_ && round_ != seen); });
            if (quit_) return;
            seen = round_;
            --wanted_;
            ++busy_;
            lock.unlock();
            work_();
            lock.lock();
            if (!--busy_) rest_.notify_one();
        }
    }
    std::vector<std::thread> crew_;
    std::mutex mutex_;
    std::condition_variable wake_, rest_;
    std::function<void()> work_;
    std::size_t round_ = 0, wanted_ = 0, busy_ = 0;
    bool quit_ = false;
};
}
