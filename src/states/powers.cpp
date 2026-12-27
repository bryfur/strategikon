#include "states/states.hpp"
namespace states {
static Question attackOn(const Power& p, int number) {
    Question q;
    q.id = "on:" + p.id, q.title = p.name, q.target = number, q.form = Question::Attack, q.want = 25;
    return q;
}
static void fill(Data& d, size_t upTo) { Question none; none.form = Question::Attack; if (d.questions.size() < upTo) d.questions.resize(upTo, none); }
int Data::add(Power p) {
    if (!room()) return -1;
    const int n = int(powers.size());
    powers.push_back(std::move(p)), fill(*this, size_t(on(n)) + 1), questions[size_t(on(n))] = attackOn(powers.back(), n);
    return n;
}
int Data::half(Power p) {
    const int n = rifted(rifts.size());
    if (n >= kPowers || own() > kHalf) return -1;
    if (rifts.empty()) tabled = powers.size();
    powers.resize(size_t(n) + 1);
    powers[size_t(n)] = std::move(p), fill(*this, size_t(on(n)) + 1), questions[size_t(on(n))] = attackOn(powers[size_t(n)], n);
    return n;
}
bool Data::add(Question q) {
    fill(*this, size_t(kLater));
    if (questions.size() >= size_t(kQuestions)) return false;
    asked.push_back(questions.size()), questions.push_back(std::move(q));
    return true;
}
int Data::letter(const std::string& id) const { for (size_t i = 0; i < matters.size(); ++i) if (matters[i].letter && matters[i].id == id) return int(i); return -1; }
}
