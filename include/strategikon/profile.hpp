#pragma once
#include <string_view>
#ifdef STRATEGIKON_PROFILE
#include STRATEGIKON_PROFILE
#else
namespace strategikon::profile {
inline constexpr char terrain[9] = "STKMAP1";
inline constexpr int borderDay = 0, musicSeed = 1;
inline constexpr char sea[9] = "STKSEA01";
inline constexpr char vectors[9] = "STKVEC1";
inline constexpr char network[9] = "STKNET3";
inline constexpr char tunnels[9] = "STKLIN1";
inline constexpr char land[9] = "STKLAND1";
inline constexpr char font[9] = "STKFNT1";
inline constexpr char models[9] = "STKMODEL";
inline constexpr char streets[] = "";
inline constexpr char patrolBasin[] = "";
inline constexpr bool article(std::string_view) { return false; }
#define STRATEGIKON_ENV "STRATEGIKON_"
#define STRATEGIKON_SAVE "STKSAVE"
}
#endif
