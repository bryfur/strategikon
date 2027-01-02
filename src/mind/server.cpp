#include "server.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <deque>
#include <mutex>
#include <set>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#define MIND_SOCKETS 1
#endif

namespace mind {
namespace {
void quote(std::string& o, std::string_view s) {
    o += '"';
    for (const unsigned char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += char(c);
        else if (c == '\n') o += "\\n";
        else if (c < 32) o += ' ';
        else o += char(c);
    }
    o += '"';
}
std::string name(char kind, std::size_t k) { char b[24]; std::snprintf(b, sizeof b, "%c%zu", kind, k); return b; }

// As much of JSON as an answer needs: walks to a member of an object, skipping what lies before it.
struct Json {
    std::string_view s;
    std::size_t at = 0;
    void space() { while (at < s.size() && std::strchr(" \t\r\n", s[at])) ++at; }
    bool is(char c) { space(); return at < s.size() && s[at] == c; }
    bool eat(char c) { return is(c) && ++at; }
    bool text(std::string* out = nullptr) {
        if (!eat('"')) return false;
        for (; at < s.size() && s[at] != '"'; ++at) { if (s[at] == '\\' && ++at >= s.size()) return false; if (out) *out += s[at]; }
        return at < s.size() && ++at;
    }
    bool skip(int deep = 0) {
        space();
        if (at >= s.size() || deep > 64) return false;
        if (s[at] == '"') return text();
        if (s[at] == '{' || s[at] == '[') {
            const bool object = s[at++] == '{';
            const char end = object ? '}' : ']';
            if (eat(end)) return true;
            do { if (object && (!text() || !eat(':'))) return false; if (!skip(deep + 1)) return false; } while (eat(','));
            return eat(end);
        }
        const std::size_t from = at;
        while (at < s.size() && !std::strchr(",]} \t\r\n", s[at])) ++at;
        return at > from;
    }
    // Calls f with each member's name; f reads the value, or returns false to have it skipped.
    template <class F> bool members(F f) {
        if (!eat('{')) return false;
        if (eat('}')) return true;
        do {
            std::string key;
            if (!text(&key) || !eat(':')) return false;
            const std::size_t here = at;
            if (!f(key)) { at = here; if (!skip()) return false; }
        } while (eat(','));
        return eat('}');
    }
    bool number(double& v) {
        space();
        char b[64];
        const std::size_t n = std::min(s.size() - at, sizeof b - 1);
        std::memcpy(b, s.data() + at, n), b[n] = 0;
        char* end = b;
        v = std::strtod(b, &end), at += std::size_t(end - b);
        return end != b && std::isfinite(v);
    }
};
}  // namespace

static std::string said(const std::pair<std::string, std::string>& option) { return option.first + (option.second.empty() ? "" : ". " + option.second); }
std::string body(const Request& r) {
    std::string o = "{\"state\":{";
    if (!r.who.empty()) o += "\"you are\":", quote(o, r.who), o += r.state.empty() ? "" : ",";
    std::map<std::string, int> used;                // two facts of one name would be one
    for (std::size_t i = 0; i < r.state.size(); ++i) {
        const int n = ++used[r.state[i].name];
        o += i ? "," : "", quote(o, n > 1 ? r.state[i].name + " " + std::to_string(n) : r.state[i].name), o += ':', quote(o, r.state[i].text);
    }
    o += "},\"questions\":{";
    for (std::size_t q = 0; q < r.questions.size(); ++q) {
        const Question& x = r.questions[q];
        std::string ask;
        for (auto& f : x.facts) ask += f.name + ": " + f.text + "\n";
        ask += x.ask;
        if (x.apart) {                              // a question for each option: is that so?
            for (std::size_t i = 0; i < x.options.size(); ++i) o += q || i ? "," : "", quote(o, name('q', q) + name('o', i)), o += ":{\"type\":\"noul\",\"instructions\":", quote(o, ask + (ask.empty() ? "" : "\n") + said(x.options[i])), o += "}";
            continue;
        }
        o += q ? "," : "", quote(o, name('q', q)), o += ":{\"type\":\"choice\",\"instructions\":", quote(o, ask), o += ",\"criteria\":{";
        for (std::size_t i = 0; i < x.options.size(); ++i) o += i ? "," : "", quote(o, name('o', i)), o += ':', quote(o, said(x.options[i]));
        o += "}}";
    }
    return o + "}}";
}

bool read(const std::string& json, const Request& r, Reply& out) {
    out.odds.assign(r.questions.size(), {});
    std::vector<std::size_t> found(r.questions.size());
    Json j{json};
    std::string error;
    const bool whole = j.members([&](const std::string& top) {
        if (top == "error") { if (j.is('{')) return j.members([&](const std::string& k) { return k == "message" && j.text(&error); }); return j.text(&error); }
        if (top != "answers") return false;
        return j.members([&](const std::string& id) {
            const std::size_t q = id.size() > 1 && id[0] == 'q' ? std::size_t(std::strtoul(id.c_str() + 1, nullptr, 10)) : r.questions.size();
            if (q >= r.questions.size()) return false;
            auto& odds = out.odds[q];
            odds.resize(r.questions[q].options.size());
            if (r.questions[q].apart) {
                const std::size_t o = id.find('o'), i = o == std::string::npos ? odds.size() : std::size_t(std::strtoul(id.c_str() + o + 1, nullptr, 10));
                return i < odds.size() && j.members([&](const std::string& k) { double v = 0; return k == "noul" && j.number(v) && (odds[i] = float(v), ++found[q], true); });
            }
            return j.members([&](const std::string& k) {
                if (k != "probabilities") return false;
                return j.members([&](const std::string& o) {
                    const std::size_t i = o.size() > 1 && o[0] == 'o' ? std::size_t(std::strtoul(o.c_str() + 1, nullptr, 10)) : odds.size();
                    double v = 0;
                    if (i >= odds.size() || !j.number(v)) return false;
                    return odds[i] = float(v), ++found[q], true;
                });
            });
        });
    });
    bool all = whole && error.empty();
    for (std::size_t q = 0; q < found.size(); ++q) all = all && found[q] == r.questions[q].options.size();
    if (!all) out.odds.clear(), out.fault = !error.empty() ? error : whole ? "an answer without all options" : "no answer: " + json.substr(0, 120);
    return all;
}

#ifdef MIND_SOCKETS
namespace {
using Clock = std::chrono::steady_clock;
int left(Clock::time_point until) { return int(std::max<int64_t>(0, std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count())); }

class Wire {                                        // one connection, kept open from request to request
public:
    explicit Wire(const std::atomic<bool>& ends) : ends_(ends) {}              // ends: nobody wants the answer any more, and nobody waits for it
    ~Wire() { shut(); }
    bool post(const std::string& address, const char* path, const std::string& what, std::string& answer, int patience, std::string& why) {
        const auto until = Clock::now() + std::chrono::milliseconds(patience);
        for (int go = 0; go < 2; ++go) {            // a connection that has lain idle may have been closed at the other end
            const bool old = fd_ >= 0;
            if (!old && !connect(address, why)) return false;
            const bool socket = address.find('/') != std::string::npos;
            std::string head = std::string(what.empty() ? "GET " : "POST ") + path + " HTTP/1.1\r\nHost: " + (socket ? "localhost" : address) + "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(what.size()) + "\r\n\r\n";
            bool some = false;
            if (send(head + what) && hear(answer, until, some, why)) return true;
            shut();
            if (!old || some || !left(until)) { if (why.empty()) why = "the connection was closed"; return false; }
        }
        return false;
    }
private:
    const std::atomic<bool>& ends_;
    int fd_ = -1;
    void shut() { if (fd_ >= 0) ::close(fd_), fd_ = -1; }
    bool connect(const std::string& a, std::string& why) {
        why.clear();
        if (a.find('/') != std::string::npos) {
            sockaddr_un u{};
            u.sun_family = AF_UNIX;
            if (a.size() >= sizeof u.sun_path) return why = "the path of the socket is too long", false;
            std::memcpy(u.sun_path, a.c_str(), a.size() + 1);
            fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (fd_ >= 0 && !::connect(fd_, reinterpret_cast<sockaddr*>(&u), sizeof u)) return true;
        } else {
            const std::size_t c = a.rfind(':');
            addrinfo want{}, *list = nullptr;
            want.ai_socktype = SOCK_STREAM;
            if (c == std::string::npos || getaddrinfo(a.substr(0, c).c_str(), a.substr(c + 1).c_str(), &want, &list)) return why = "no such address: " + a, false;
            for (auto* i = list; i; i = i->ai_next) {
                fd_ = ::socket(i->ai_family, i->ai_socktype | SOCK_CLOEXEC, i->ai_protocol);
                const int one = 1;
                if (fd_ >= 0 && !::connect(fd_, i->ai_addr, i->ai_addrlen)) { setsockopt(fd_, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one), freeaddrinfo(list); return true; }
                shut();
            }
            freeaddrinfo(list);
        }
        why = "nobody answers at " + a;
        shut();
        return false;
    }
    bool send(const std::string& s) {
        for (std::size_t at = 0; at < s.size();) {
            const ssize_t n = ::send(fd_, s.data() + at, s.size() - at, MSG_NOSIGNAL);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            at += std::size_t(n);
        }
        return true;
    }
    bool more(std::string& in, Clock::time_point until, std::string& why) {
        pollfd p{fd_, POLLIN, 0};
        int n;
        while ((n = ::poll(&p, 1, std::min(100, left(until)))) < 0 ? errno == EINTR : !n && !ends_ && left(until)) {}
        if (n <= 0) return why = "it takes too long", false;
        char b[16384];
        const ssize_t k = ::recv(fd_, b, sizeof b, 0);
        if (k <= 0) return false;
        return in.append(b, std::size_t(k)), true;
    }
    bool hear(std::string& answer, Clock::time_point until, bool& some, std::string& why) {
        std::string in;
        std::size_t end;
        while ((end = in.find("\r\n\r\n")) == std::string::npos) { if (in.size() > 65536 || !more(in, until, why)) return false; some = true; }
        std::string head = in.substr(0, end + 2);
        for (char& c : head) c = char(std::tolower(static_cast<unsigned char>(c)));
        in.erase(0, end + 4);
        const std::size_t length = head.find("\r\ncontent-length:");
        const bool pieces = head.find("\r\ntransfer-encoding: chunked") != std::string::npos, last = head.find("\r\nconnection: close") != std::string::npos;
        if (pieces) {
            answer.clear();
            for (;;) {
                std::size_t e;
                while ((e = in.find("\r\n")) == std::string::npos) if (!more(in, until, why)) return false;
                const std::size_t n = std::strtoul(in.c_str(), nullptr, 16);
                if (n > (64u << 20)) return false;
                while (in.size() < e + 2 + n + 2) if (!more(in, until, why)) return false;
                answer.append(in, e + 2, n), in.erase(0, e + 4 + n);
                if (!n) break;
            }
        } else {
            if (length == std::string::npos) return false;
            const std::size_t n = std::strtoul(head.c_str() + length + 17, nullptr, 10);
            if (n > (64u << 20)) return false;
            while (in.size() < n) if (!more(in, until, why)) return false;
            answer = in.substr(0, n);
        }
        if (last) shut();
        return true;
    }
};

class Server : public Model {
public:
    explicit Server(Service s) : s_(std::move(s)) { for (int i = 0; i < std::max(1, s_.connections); ++i) hands_.emplace_back([this] { work(); }); }
    ~Server() override {
        { const std::lock_guard<std::mutex> l(m_); ends_ = true; }
        asked_.notify_all(), told_.notify_all();
        for (auto& t : hands_) t.join();
        if (child_ > 0) {
            kill(child_, SIGTERM);
            for (int i = 0; i < 50 && waitpid(child_, nullptr, WNOHANG) == 0; ++i) { if (i == 49) kill(child_, SIGKILL), waitpid(child_, nullptr, 0); std::this_thread::sleep_for(std::chrono::milliseconds(100)); }
            if (s_.address.find('/') != std::string::npos) ::unlink(s_.address.c_str());
        }
    }
    void submit(uint64_t ticket, Request r) override { { const std::lock_guard<std::mutex> l(m_); open_.push_back({ticket, std::move(r)}); } asked_.notify_one(); }
    Reply take(uint64_t ticket) override {
        std::unique_lock<std::mutex> l(m_);
        told_.wait(l, [&] { return done_.count(ticket) || ends_; });
        Reply r = std::move(done_[ticket]);
        done_.erase(ticket);
        return r;
    }
    bool ready(uint64_t ticket) const override { const std::lock_guard<std::mutex> l(m_); return done_.count(ticket); }
    void drop(uint64_t ticket) override { const std::lock_guard<std::mutex> l(m_); if (std::erase_if(open_, [&](auto& o) { return o.first == ticket; }) || done_.erase(ticket)) return; unwanted_.insert(ticket); }
    std::string status() const override { const std::lock_guard<std::mutex> l(m_); return why_.empty() ? "answers at " + s_.address : why_; }
private:
    Service s_;
    mutable std::mutex m_;
    std::mutex starts_;
    std::condition_variable asked_, told_;
    std::deque<std::pair<uint64_t, Request>> open_;
    std::map<uint64_t, Reply> done_;
    std::set<uint64_t> unwanted_;                   // under way, and dropped
    std::vector<std::thread> hands_;
    std::string why_ = "not asked yet";
    pid_t child_ = -1;
    std::atomic<bool> ends_ = false;                // written under m_, read without it while an answer is on its way
    bool tried_ = false;
    Clock::time_point again_{};                     // after a failure nobody is kept waiting before that

    bool ended() const { const std::lock_guard<std::mutex> l(m_); return ends_; }
    bool lives(Wire& w) { std::string a, why; return w.post(s_.address, "/health", "", a, 2000, why) && a.find("\"ok\"") != std::string::npos; }
    // Whoever comes first starts it, the others wait for that.
    void rouse(Wire& w) {
        if (s_.command.empty()) return;
        const std::lock_guard<std::mutex> one(starts_);
        if (tried_ || lives(w)) return;
        tried_ = true;
        std::vector<char*> l;
        for (auto& a : s_.command) l.push_back(a.data());
        l.push_back(nullptr);
        const pid_t own = getpid();
        child_ = fork();
        if (child_ == 0) {
#ifdef __linux__
            if (prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != own) _exit(127);             // a game that falls over does not leave gigabytes of the card behind
#endif
            execvp(l[0], l.data());
            _exit(127);
        }
        const auto until = Clock::now() + std::chrono::milliseconds(s_.start);
        while (left(until) && !ended() && !lives(w)) { if (waitpid(child_, nullptr, WNOHANG) == child_) { child_ = -1; return; } std::this_thread::sleep_for(std::chrono::milliseconds(200)); }
    }
    void work() {
        Wire w(ends_);
        for (;;) {
            std::pair<uint64_t, Request> q;
            bool waits;
            {
                std::unique_lock<std::mutex> l(m_);
                asked_.wait(l, [&] { return ends_ || !open_.empty(); });
                if (ends_) return;
                q = std::move(open_.front()), open_.pop_front(), waits = Clock::now() < again_;
            }
            Reply r;
            if (!q.second.questions.empty()) {
                const auto t = Clock::now();
                std::string answer, why;
                if (waits) r.fault = status();
                else {
                    rouse(w);
                    if (!w.post(s_.address, "/v1/systemone", body(q.second), answer, s_.patience, why)) r.fault = why;
                    else read(answer, q.second, r);
                    r.ms = std::chrono::duration<float, std::milli>(Clock::now() - t).count();
                    const std::lock_guard<std::mutex> l(m_);
                    why_ = why;
                    if (!why.empty()) again_ = Clock::now() + std::chrono::seconds(3);
                }
            }
            { const std::lock_guard<std::mutex> l(m_); if (!unwanted_.erase(q.first)) done_[q.first] = std::move(r); }
            told_.notify_all();
        }
    }
};
}  // namespace
std::shared_ptr<Model> serve(Service s) { return std::make_shared<Server>(std::move(s)); }
#else
std::shared_ptr<Model> serve(Service) { return nullptr; }
#endif
}  // namespace mind
