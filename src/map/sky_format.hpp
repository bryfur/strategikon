namespace map {
#ifdef STRATEGIKON_WEATHER_PROFILE
#include STRATEGIKON_WEATHER_PROFILE
#else
constexpr char pagedSky[] = "SKYSK01", packedSky[] = "SKYSK02";
constexpr unsigned firstSky = 10101, lastSky = 99990101, minimumDays = 1;
#endif
}
