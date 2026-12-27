#pragma once
#include "time.hpp"
#include <string>
namespace nation {
inline constexpr int firstYear = 1;
inline constexpr char programmeCause[] = "programme", mobilisationCause[] = "mobilisation";
inline constexpr int baseYear = STRATEGIKON_EPOCH_YEAR, baseMonth = 1;
inline constexpr int earliestCohort = baseYear - 60, latestCohort = baseYear - 5;
inline constexpr int oldestDraft = baseYear - 40, youngestDraft = baseYear - 18;
inline constexpr char civilGoods[] = "civil_goods";
struct Names {
    std::string boats = "Submarines";
    bool capitalized() const { return false; }
};
}
