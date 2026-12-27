#pragma once
namespace arsenal {
#ifdef STRATEGIKON_COST_PER_HOUR
inline constexpr double costPerHour = STRATEGIKON_COST_PER_HOUR;
#else
inline constexpr double costPerHour = 1.0;
#endif
static_assert(costPerHour > 0);
}
