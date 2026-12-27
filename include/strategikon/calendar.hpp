#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>

namespace strategikon {

struct Date { int year, month, day; };

constexpr int serial(int y, int m, int d) {                     // days since some fixed day, by the Gregorian rules
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy;
}
template<int EpochYear> struct Gregorian {
static constexpr int kZero = serial(EpochYear, 1, 1);
static constexpr int dayOf(int year, int month, int day) { return serial(year, month, day) - kZero; }
static constexpr int dayOf(Date d) { return dayOf(d.year, d.month, d.day); }
static constexpr int daysIn(int y, int m) { return serial(m == 12 ? y + 1 : y, m == 12 ? 1 : m + 1, 1) - serial(y, m, 1); }
static constexpr Date dateOf(int day) {
    int z = day + kZero;                                        // the inverse of serial()
    const int era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, m = mp + (mp < 10 ? 3 : -9);
    return {yoe + era * 400 + (m <= 2), m, doy - (153 * mp + 2) / 5 + 1};
}
static constexpr int monthOf(int day) { const Date d = dateOf(day); return (d.year - EpochYear) * 12 + d.month - 1; }        // months since January EpochYear
static constexpr Date dateOfMonth(int m) { const int y = m >= 0 ? m / 12 : -((11 - m) / 12); return {EpochYear + y, m - y * 12 + 1, 1}; }        // its first day
static constexpr int dayOfYear(int day) { const Date d = dateOf(day); return serial(d.year, d.month, d.day) - serial(d.year, 1, 1); }        // 0 is 1 January

static inline const char* monthName(int month) {                       // 1 to 12
    static const char* const names[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    return names[(month + 11) % 12];
}
static inline std::string words(int day) { const Date d = dateOf(day); return std::to_string(d.day) + " " + monthName(d.month) + " " + std::to_string(d.year); }        // "1 September 1939"
static inline bool read(const char* text, int& day) {                  // "1939-09-01"
    int y, m, d;
    if (std::sscanf(text, "%d-%d-%d", &y, &m, &d) != 3 || m < 1 || m > 12 || d < 1 || d > daysIn(y, m)) return false;
    day = dayOf(y, m, d);
    return true;
}

};
} // namespace strategikon
