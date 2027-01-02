// Leads any side in any strategy game. Each area of a game (combat, economy, diplomacy ...) is a Mode: it says what has to be decided, which courses are open,
// and carries out the one that is chosen. A Director asks a Model about all of them on the tick and gives the answers back a fixed number of ticks later, so
// the course of a game does not depend on how fast the model is.
//
//   mind::Director d(model);
//   d.add(economy), d.add(combat);                 // modes, in the same order in every run
//   d.enlist({1, "Coast", "the council of Coast"});
//   d.tick(now);                                   // once per tick of the game
//
// A mode offers only what its actor could order and tells it only what that actor can know.
#pragma once
#include <strategikon/archive.hpp>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace mind {
using Tick = int64_t;
constexpr std::size_t kMost = 255;                  // options a model can weigh at once

struct Fact { std::string name, text; bool operator==(const Fact&) const = default; };

// An order as plain data: it can be saved, sent and replayed. What verb and args mean is its mode's affair.
struct Action {
    int32_t mode = -1, verb = 0;
    std::array<int64_t, 6> args{};
    bool operator==(const Action&) const = default;
};
struct Option {
    std::string label, detail;
    Action action;
    float prior = 0;                                // what the game's own rules think of it; decides where there is no model. Beside a model see Decision::trust
    bool further = false;                           // choosing it leads to another question: Mode::refine
};
struct Decision {
    std::string ask;
    std::vector<Fact> facts;                        // about this question alone
    std::vector<Option> options;                    // none: there is nothing to decide after all
    int pass = -1;                                  // the option that does nothing. It is taken only with more than half of the weight, however many others share the rest
    // How much the model's word counts beside the rules. Below 0 it decides alone. From 0 on the priors are logarithms of weights, and the choice is the greatest prior + trust * log(odds), or log(odds / (1 - odds)) of a statement:
    // a second opinion, which turns what the rules find nearly equal and leaves alone what they are sure of.
    float trust = -1;
    int orders = 1;                                 // the options are read in so many orders and the mean counts: a list of more than three is else half decided by who stands first
    bool apart = false;                             // each option is a statement, judged by itself as true or not: among many, "wait" would draw the answer. odds are then the chance of each
};
// Something that may have to be decided. subject is the mode's own name for it and stays the same from tick to tick.
struct Matter { uint64_t subject = 0; Tick every = 1; float urgency = 1; };
struct Outcome {
    bool done = false;                              // false: it could not be carried out any more
    std::string note = {};                               // what came of it, told to the actor in later questions
    std::string intent = {};                             // a standing aim that every other mode is told of, until this mode states another
    Tick rest = 0;                                  // leave the matter alone for so long
};
enum class Pace : uint8_t { Lasting, Slow, Quick };  // how often a fact changes. Lasting ones come first in a briefing: a model that reads one way only can keep them
struct Briefing {
    std::vector<Fact> facts[3];
    void tell(Pace p, std::string name, std::string text) { facts[std::size_t(p)].push_back({std::move(name), std::move(text)}); }
};

class Mode {
public:
    virtual ~Mode() = default;
    virtual std::string name() const = 0;           // "combat"
    virtual void brief(int /*actor*/, Briefing&) const {}                          // what this area adds to every question, also those of other modes
    virtual void survey(int actor, std::vector<Matter>&) const = 0;            // cheap: it is asked every tick
    virtual void frame(int actor, uint64_t subject, Decision&) const = 0;      // only for matters whose turn has come
    virtual void refine(int /*actor*/, const Action&, Decision&) const {}          // after an option with `further`: where, how much
    virtual Outcome apply(int actor, const Action&) = 0;                       // checks again: other orders of the same tick went before it
    // For a game whose rules decide by themselves, at their own time: the answer is advice, the mode writes it down for them and returns true, and nothing is applied. odds is never empty.
    virtual bool advise(int actor, uint64_t subject, const Decision&, const std::vector<float>& odds) { return (void)actor, (void)subject, (void)odds, false; }
};

// ---- The model -------------------------------------------------------------------------------------------------
struct Question { std::string ask; std::vector<Fact> facts; std::vector<std::pair<std::string, std::string>> options; bool apart = false; };
struct Request { std::string who; std::vector<Fact> state; std::vector<Question> questions; };         // one actor, one situation, questions that do not see each other's answers
struct Reply { std::vector<std::vector<float>> odds; float ms = 0; std::string fault; };                // odds of each option of each question
class Model {
public:
    virtual ~Model() = default;
    virtual void submit(uint64_t ticket, Request) = 0;      // returns at once
    virtual Reply take(uint64_t ticket) = 0;                // waits for it
    virtual bool ready(uint64_t) const { return true; }     // it would not wait
    virtual void drop(uint64_t ticket) { take(ticket); }    // nobody wants that answer any more
    virtual std::string status() const = 0;
};
// Nobody: it has no answer, and the highest prior decides, as wherever a model has none.
class Priors : public Model {
public:
    void submit(uint64_t ticket, Request r) override;
    Reply take(uint64_t ticket) override;
    std::string status() const override { return "no model: the highest prior decides"; }
};
// Any function in place of a model, for tests and for playing back answers.
class Scripted : public Model {
public:
    explicit Scripted(std::function<Reply(const Request&)> f) : says_(std::move(f)) {}
    void submit(uint64_t ticket, Request r) override { ready_[ticket] = says_(r); }
    Reply take(uint64_t ticket) override { Reply r = std::move(ready_[ticket]); ready_.erase(ticket); return r; }
    std::string status() const override { return "scripted"; }
private:
    std::function<Reply(const Request&)> says_;
    std::map<uint64_t, Reply> ready_;
};

// ---- The director ----------------------------------------------------------------------------------------------
struct Actor { int id = 0; std::string name, role = {}, character = {}; };       // role: "the government of Coast"; character: how it is, one or two sentences

struct Settings {
    int budget = 8;                                 // questions to one actor in one round
    Tick latency = 1, every = 1;                    // ticks until an answer holds, at least one; ticks between rounds
    Tick late = -1;                                 // an answer that is not there by then is waited for, and the game stands still: so it goes the same way on a slow machine. From 0 on
                                                    // the game goes on, and after so many ticks more the priors decide
    int recall = 8;                                 // orders it is reminded of
    float variety = 0;                              // 0: always the likeliest option; 1: by their odds
    uint64_t seed = 1;                              // of variety
    std::size_t journal = 2000;
    std::function<std::string(Tick)> date;          // "4 May 1680"; without it the number of the tick
};
struct Entry {                                      // one decision, for whoever wants to know why
    uint64_t serial = 0;
    Tick asked = 0, held = 0;
    int actor = 0, mode = 0, pick = -1;
    int rules = -1;                                 // what the priors alone would have taken
    bool advice = false;                            // the mode has written it down for the game's own rules: pick is the likeliest answer, and no order
    uint64_t subject = 0;
    std::vector<Fact> state;
    Decision decision;
    std::vector<float> odds;                        // empty: nobody was asked, or nobody answered
    float ms = 0;                                   // of the whole round
    std::string fault;
    Outcome outcome;
};

class Director {
public:
    explicit Director(std::shared_ptr<Model> m, Settings s = {}) : model_(std::move(m)), settings(std::move(s)) {}
    int add(Mode& m);                               // its number, Action::mode. The mode must outlive the director
    void enlist(Actor a);
    void dismiss(int actor);
    void tick(Tick now);                            // carries out what is due, then asks what comes next
    void wake(int actor, int mode, uint64_t subject, float urgency = 10);      // something has happened: at the head of the next round
    std::string intent(int actor, int mode) const;
    Request draft(int actor, int mode, uint64_t subject, Tick now, Decision& d) const;      // what would be sent about that matter today, and nobody is asked: for whoever writes down lessons. d: the same with its actions and priors. No options: there is nothing to decide
    const std::deque<Entry>& journal() const { return journal_; }
    const std::vector<Actor>& actors() const { return actors_; }
    const std::string& modeName(int mode) const { return names_[std::size_t(mode)]; }
    Model& model() const { return *model_; }
    std::function<void(const Entry&)> heard;        // each decision as it is carried out
    // What it has asked, remembers and waits for. The same modes and actors have to be there when it is loaded. Answers that are there are written down,
    // so that whoever reads the file goes on the same way, with another model or with none. It waits for those that are under way; wait false: they are put again by whoever reads it.
    std::vector<uint8_t> save(bool wait = true);
    bool load(const std::vector<uint8_t>& bytes);

private:
    struct Key { int32_t mode = 0; uint64_t subject = 0; auto operator<=>(const Key&) const = default; };
    struct Open { Key key; Decision decision; int depth = 0; };
    struct Round { uint64_t ticket = 0; Tick asked = 0, due = 0; std::vector<Fact> state; std::vector<Open> open; bool told = false; Reply reply; };       // told: the answer has been taken already
    struct Memory { Tick tick = 0; int32_t mode = 0; std::string text; };
    struct Desk {
        std::map<Key, Tick> next;                   // when a matter is due again
        std::map<Key, float> woken;
        std::map<int32_t, std::string> intents;
        std::map<int32_t, Tick> served;             // when a mode last had a question of its own
        std::vector<Memory> recent;
        std::vector<Open> follow;                   // questions that came out of answers
        std::vector<Round> rounds;
    };
    std::shared_ptr<Model> model_;
    std::vector<Mode*> modes_;
    std::vector<std::string> names_;
    std::vector<Actor> actors_;
    std::map<int, Desk> desks_;
    std::deque<Entry> journal_;
    uint64_t ticket_ = 0, serial_ = 0;
    Tick now_ = -1;
    std::string date(Tick t) const { return settings.date ? settings.date(t) : std::to_string(t); }
    void settle(const Actor&, Desk&, Round);
    void open(const Actor&, Desk&);
    void put(const Actor&, const Round&);
    Request request(const Actor&, const Round&) const;
    std::vector<Fact> state(const Actor&, const Desk&, Tick now) const;
    int choose(const Actor&, const Open&, const std::vector<float>& odds, Tick asked, std::size_t place) const;
    double chance(const Actor&, Tick asked, std::size_t place) const;
    void tell(Entry, Decision);
    template <class A> void visit(A&);
public:
    Settings settings;
};
}  // namespace mind
