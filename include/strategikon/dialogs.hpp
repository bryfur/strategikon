#pragma once
#include <cstddef>
#include <functional>
#include <vector>
#include <utility>
namespace strategikon {
class Slips {
public:
    struct Slip {
        int which = 0;
        bool his = false;                                       // for those he has in hand: it goes when he takes others, a tool, or puts the papers away. Else it waits below until he has answered
        std::vector<int> hand = {};
        std::function<bool()> about = {};                       // false: what it was about is no more
        std::function<void()> gone = {};                        // whoever has laid it forgets what was on it
        bool ran = false;                                       // the clock ran, and this has stopped it, or the news that brought it an instant before
        double minute = 0;
        int drawn = -10;
    };
    struct Table { bool& paused; bool& papers; const std::vector<int>& hand; double minute; bool tool = false, modal = false; };       // modal: a page lies over all of them

    void lay(Slip s, Table t) {
        look(t);
        s.ran |= !t.paused, s.minute = t.minute, s.drawn = -10;
        for (std::size_t i = lying_.size(); i-- > 0;) if (lying_[i].which == s.which || (s.his && lying_[i].his)) s.ran |= take(i).ran;
        t.paused = t.papers = true;
        lying_.push_back(std::move(s));
    }
    void tend(Table t) {
        look(t);
        for (std::size_t i = lying_.size(); i-- > 0;) if (i < lying_.size()) {
            const Slip& s = lying_[i];
            if ((s.his && (t.hand != s.hand || !t.papers || t.tool)) || (s.about && !s.about())) end(i, t);
        }
    }
    void close(int which, Table t) { look(t); for (std::size_t i = lying_.size(); i-- > 0;) if (i < lying_.size() && lying_[i].which == which) end(i, t); }
    void clear() { while (!lying_.empty()) take(lying_.size() - 1); }                       // another war
    bool has(int which) const { for (auto& s : lying_) if (s.which == which) return true; return false; }
    bool his() const { for (auto& s : lying_) if (s.his) return true; return false; }
    bool top(int which) const { return !lying_.empty() && lying_.back().which == which; }
    bool shows(int which, int frame) { if (!top(which)) return false; lying_.back().drawn = frame; return true; }
    bool signs(int which, int frame) const { return top(which) && lying_.back().drawn >= frame - 1; }

private:
    // Whoever has let the clock run while a slip lay there has it in his own hand from then on; what stops it later is not the slip.
    void look(Table t) { for (auto& s : lying_) if (!t.paused || t.minute != s.minute) s.ran = false, s.minute = t.minute; }
    Slip take(std::size_t i) {
        Slip s = std::move(lying_[i]);
        lying_.erase(lying_.begin() + long(i));
        if (s.gone) s.gone();
        return s;
    }
    void end(std::size_t i, Table t) {
        if (!take(i).ran) return;
        if (i < lying_.size()) lying_[i].ran = true;            // another one lies over it: that lets it run when it goes
        else if (!t.modal) t.paused = false;
    }
    std::vector<Slip> lying_;
};
}  // namespace strategikon
