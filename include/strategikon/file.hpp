// A file that somebody wants to read: taken whole before anybody looks into it, asked for again for up to half a second if the disk does not give it, and if it never does, with what the system says.
// On 2 January 2027 a war did not begin on a busy machine with a shared disk, three times in a day, each time because of another file that was there a moment later; and nobody had written down why.
//     strategikon::File in(path);                            as an std::ifstream: what is not there is not there
//     strategikon::File in(path, strategikon::Must);         it has to be there: "no such file" is not taken for an answer at once either
//     in.why                                                 empty, or "cannot read data/states/done.tsv: Stale file handle (116)"
#pragma once
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace strategikon {
enum Need { May, Must };
inline Need given(const std::string& path) { return path.starts_with("data/") ? Must : May; }          // what lies in data/ is given out whole with the program
// What had to be there and could not be read, since the program began. Not every reader can say so to whoever asked; who begins something that needs them all looks here whether the list has grown, and does
// not begin it: a table that is passed over in silence makes another war.
struct Lacking {
    std::mutex m;
    std::vector<std::string> all;
    static Lacking& list() { static Lacking l; return l; }
    static size_t count() { auto& l = list(); std::lock_guard g(l.m); return l.all.size(); }
    static std::string since(size_t n) { auto& l = list(); std::lock_guard g(l.m); return n < l.all.size() ? l.all[n] : std::string(); }          // the first after that, or nothing
};
// What `ask` says is an error of the system, 0 for none. The last answer, in words; nothing if it has gone well.
template <class Ask> std::string again(const std::string& path, Need need, Ask ask) {
    int waited = 0, first = 0, e = 0;
    for (int ms : {5, 15, 40, 80, 140, 220, 0}) {
        if (!(e = ask())) {
            if (waited) std::fprintf(stderr, "READ AGAIN: %s could be read only after %d ms: %s (%d)\n", path.c_str(), waited, std::strerror(first), first);
            return {};
        }
        if (!first) first = e;
        const bool settled = (e == ENOENT && need == May) || path.empty() || e == ENOTDIR || e == EISDIR || e == EACCES || e == EPERM || e == ENAMETOOLONG;          // another time the answer is the same
        if (settled || !ms) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(ms)), waited += ms;
    }
    const std::string why = "cannot read " + path + ": " + std::strerror(e) + " (" + std::to_string(e) + ")";
    if (need == Must) { auto& l = Lacking::list(); std::lock_guard g(l.m); l.all.push_back(why); }
    if (need == Must || e != ENOENT) std::fprintf(stderr, "NOT READ: %s, asked for %d ms%s\n", why.c_str(), waited, need == Must ? "" : ". The game goes on WITHOUT WHAT STANDS IN IT");
    return why;
}
// All of it, into a string or bytes; "r" as the system writes its lines, "rb" as it lies there.
template <class Text> std::string whole(const std::string& path, Text& text, Need need = May, const char* how = "r") {
    return again(path, need, [&]() -> int {
        text.clear(), errno = 0;
        std::FILE* const f = std::fopen(path.c_str(), how);
        if (!f) return errno ? errno : EIO;
        errno = 0;
        size_t room = 1 << 16, n = 0;
        if (how[1] == 'b' && !std::fseek(f, 0, SEEK_END)) room = size_t(std::max(0L, std::ftell(f))) + 1, std::rewind(f);          // at once: in a browser every call goes by the page's thread
        for (size_t k = 1; k > 0; n += k) {
            if (text.size() < n + room) text.resize(n + room);
            k = std::fread(text.data() + n, 1, text.size() - n, f), room = 1 << 16;
            if (std::feof(f)) { n += k; break; }
        }
        text.resize(n);
        const int e = std::ferror(f) ? (errno ? errno : EIO) : 0;          // half a file is worse than none
        std::fclose(f);
        return e;
    });
}
inline std::vector<uint8_t> bytes(const std::string& path, Need need = May, std::string* why = nullptr) {
    std::vector<uint8_t> b;
    const std::string w = whole(path, b, need, "rb");
    if (!w.empty()) b.clear();
    if (why) *why = w;
    return b;
}
struct File : std::istringstream {
    std::string why;
    File() = default;
    explicit File(const std::string& path, Need need = May) { open(path, need); }
    bool open(const std::string& path, Need need = May) {
        std::string text;
        why = whole(path, text, need), clear(), str(std::move(text));
        if (!why.empty()) setstate(std::ios::failbit);
        return why.empty();
    }
};
}  // namespace strategikon
