#pragma once
#include "calendar.hpp"

namespace strategikon {
// For games that choose the start date from scenario data at runtime.
// Day zero is the supplied Gregorian date, including its month and day.
class Epoch {
    using Calendar = Gregorian<1>;
    int start_;
public:
    explicit constexpr Epoch(Date start) : start_(Calendar::dayOf(start)) {}
    constexpr int dayOf(Date date) const { return Calendar::dayOf(date) - start_; }
    constexpr Date dateOf(int day) const { return Calendar::dateOf(start_ + day); }
    std::string words(int day) const { return Calendar::words(start_ + day); }
};
}
