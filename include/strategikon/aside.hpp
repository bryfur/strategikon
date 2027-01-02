#pragma once
// Work beside the thread that draws: that one asks for it, goes on, and looks in every picture whether it is done.
//   busy_ = strategikon::aside([job] { return work(*job); });  ...  if (busy_.valid() && busy_.wait_for(0s) == std::future_status::ready) take(busy_.get());
// Natively each piece has a thread of its own: std::async. In a browser only the page's own thread can start one, and whoever asks for it waits until that has time: a page that was busy for two seconds (something
// unpacked, its rubbish collected, a picture of it taken) held our picture up for two seconds. So some helpers stand ready there, and a piece is given to whoever is free.
// What differs: a future of std::async waits when it is thrown away, one of a helper does not. So a piece holds all it needs itself, or its owner waits before he goes: if (busy_.valid()) busy_.wait();
// A piece that waits for another one does not belong here: all helpers might be waiting. Workers may be used in one, for there the caller does the work himself if nobody is free.
#include <future>
#include <type_traits>
#include <utility>
#ifdef __EMSCRIPTEN__
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <pthread.h>
#endif

namespace strategikon {
#ifdef __EMSCRIPTEN__
class Helpers {
public:
    static Helpers& all() { static Helpers* const h = new Helpers; return *h; }         // never ends, as little as the page's program does
    // So many stand ready from now on. To be called before the first picture, for this itself asks the page's thread.
    void stand(int many) {
        for (; standing_ < many; ++standing_) {
            pthread_attr_t how;
            pthread_attr_init(&how), pthread_attr_setstacksize(&how, 8 << 20), pthread_attr_setdetachstate(&how, PTHREAD_CREATE_DETACHED);      // a whole war is made on it: two megabytes are too few
            pthread_t t;
            const int r = pthread_create(&t, &how, [](void* p) -> void* { static_cast<Helpers*>(p)->work(); return nullptr; }, this);
            pthread_attr_destroy(&how);
            if (r) break;
        }
    }
    void give(std::function<void()> f) {
        if (!standing_) stand(kHelpers);
        if (!standing_) return f();                                 // no thread to be had: then the picture stands for as long as it takes
        { std::lock_guard l(mutex_); waiting_.push_back(std::move(f)); }
        wake_.notify_one();
    }
    static constexpr int kHelpers = 8;                              // two of them work for the stage as long as a war lasts

private:
    void work() {
        for (;;) {
            std::function<void()> f;
            { std::unique_lock l(mutex_); wake_.wait(l, [&] { return !waiting_.empty(); }); f = std::move(waiting_.front()), waiting_.pop_front(); }
            f();
        }
    }
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> waiting_;
    int standing_ = 0;                                              // only the thread that draws counts them
};
#endif

template <class F> auto aside(F&& f) -> std::future<std::invoke_result_t<std::decay_t<F>>> {
#ifdef __EMSCRIPTEN__
    auto task = std::make_shared<std::packaged_task<std::invoke_result_t<std::decay_t<F>>()>>(std::forward<F>(f));
    auto comes = task->get_future();
    Helpers::all().give([task]() mutable { (*task)(); task.reset(); });
    return comes;
#else
    return std::async(std::launch::async, std::forward<F>(f));
#endif
}
}  // namespace strategikon
