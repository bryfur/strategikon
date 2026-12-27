#pragma once
#include "calendar.hpp"
#ifndef STRATEGIKON_EPOCH_YEAR
#define STRATEGIKON_EPOCH_YEAR 1
#endif
namespace calendar {
using strategikon::Date, strategikon::serial;
using Clock = strategikon::Gregorian<STRATEGIKON_EPOCH_YEAR>;
constexpr int kZero = Clock::kZero;
constexpr int dayOf(int year, int month, int day) { return Clock::dayOf(year, month, day); }
constexpr int dayOf(Date d) { return Clock::dayOf(d); }
constexpr int daysIn(int y, int m) { return Clock::daysIn(y, m); }
constexpr Date dateOf(int day) { return Clock::dateOf(day); }
constexpr int monthOf(int day) { return Clock::monthOf(day); }
constexpr Date dateOfMonth(int m) { return Clock::dateOfMonth(m); }
constexpr int dayOfYear(int day) { return Clock::dayOfYear(day); }
inline const char* monthName(int month) { return Clock::monthName(month); }
inline std::string words(int day) { return Clock::words(day); }
inline bool read(const char* text, int& day) { return Clock::read(text, day); }

}
