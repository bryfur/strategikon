// Sets of small numbers: countries (Nations), governments (states::Bits), questions. A type of its own for each, so that the compiler finds whoever mixes them up, or takes one for a number.
//   Nations foes;  foes.add(him);  if (foes.has(o)) ...  for (int o : foes) ...  foes & ~Nations{me, him}
#pragma once
#include <strategikon/set.hpp>
#include <bit>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string>

constexpr int kNations = 192;
constexpr int kFar = 64;

using strategikon::Set, strategikon::visitSet;
using Nations = Set<kNations, struct OfNations>;
constexpr int kHolders = 128;
using Holders = Set<kHolders, struct OfHolders>;

// A list with a place for every country, to bytes and back: of the 64 there once were, as long as nothing stands beyond them.
template <class A, class V, class F> void visitCountries(A& a, V& v, F each) {
    auto n = uint32_t(v.size());
    if constexpr (!A::reading) if (n == uint32_t(kNations)) {
        bool beyond = false;
        for (std::size_t i = kFar; i < v.size(); ++i) if constexpr (requires { v[i].empty(); }) beyond |= !v[i].empty(); else beyond |= bool(v[i]);
        if (!beyond) n = kFar;
    }
    a.number(n);
    if constexpr (A::reading) { if (n && n != uint32_t(kFar) && n != uint32_t(kNations)) a.ok = false, n = 0; v.clear(), v.resize(n ? std::size_t(kNations) : 0); }
    for (std::size_t i = 0; i < n && a.ok; ++i) each(v[i]);
}
