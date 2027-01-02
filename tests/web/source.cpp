// Does anybody who needs a piece of a far file have to wait for the courtesy of a thread that reads ahead? In Node, without a browser:
//   em++ -std=c++23 -O1 -pthread -sPROXY_TO_PTHREAD -sEXIT_RUNTIME -sPTHREAD_POOL_SIZE=8 -sINITIAL_MEMORY=512MB -sNODERAWFS=1 -Isrc tests/web/source.cpp \
//        src/web/source.cpp src/map/source.cpp LESS.cpp -o far.js && node far.js BIGFILE
// LESS.cpp: map::less::restore() that returns false; nothing here is packed. On 1 January 2027 the piece came after 9.8 seconds, since then after 6 ms.
#include "map/source.hpp"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

int main(int n, char** v) {
    if (n < 2) return puts("a file of 200 MB or more, please"), 2;
    const auto f = map::openSource(v[1]), other = map::openSource(v[1]);
    if (!f || !other) return puts("no such file"), 2;
    std::atomic<bool> over = false;
    std::vector<std::thread> crew;
    for (uint64_t k = 0; k < 4; ++k) crew.emplace_back([&, k] {                       // the land: the line is never free
        std::vector<uint8_t> room;
        for (uint64_t at = k << 24; !over; at = (at + (8 << 20)) % (100ull << 20)) other->read(at, 8 << 20, room);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::thread ahead([&] { std::vector<uint8_t> room; map::later = true, f->read(150ull << 20, 1000, room); });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    std::vector<uint8_t> room;
    const auto t = std::chrono::steady_clock::now();
    const bool there = f->read(150ull << 20, 1000, room);                            // the game needs the piece that `ahead` has in hand
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
    over = true;
    for (auto& c : crew) c.join();
    ahead.join();
    printf("%s: waited %.0f ms for the piece in hand\n", there && ms < 2000 ? "ok" : "FAIL", ms);
    return there && ms < 2000 ? 0 : 1;
}
