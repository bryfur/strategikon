# Strategikon

Strategikon is a C++20 engine for real-time grand strategy games.
[The Weight of Nations](https://github.com/bryfur/the-weight-of-nations)
uses its simulation, map, renderer and sound modules. The smaller
[Archipelago](examples/archipelago.cpp) example runs a coastguard simulation
starting in 1680 with no map assets or WWII game checkout.

## Build and test

Use CMake 3.22 or newer, GCC or Clang, and zstd development headers.
To skip the industrial simulation compile checks, configure with
`-DSTRATEGIKON_CHECK_MODULES=OFF`. Four tests still build. The default build also checks truncated map input and links all objects from the arsenal, physics and research modules into a test program.

```sh
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/archipelago 1750-06-01
```

## Start a game

With Strategikon checked out beside your project, add these lines after
a CMake project declaration enabling C and C++.

```cmake
add_subdirectory(../strategikon strategikon)
add_executable(islands ../strategikon/examples/archipelago.cpp)
target_link_libraries(islands PRIVATE Strategikon::Command Strategikon::Runtime)
```

* `Strategikon::Strategikon` exposes the headers. The [core](include/strategikon)
  includes calendar and clock policies, resource allocation, graph search,
  worker scheduling, binary archives, paged storage and UI primitives.
* `Strategikon::Runtime` supplies native save file operations.
* `Strategikon::Math` supplies reproducible math functions and compiler flags.
  See [maths](src/maths) for source notices and implementation details.
* `Strategikon::Command` builds the strategic planner. The host supplies
  observations, objectives and movement costs.

## Game configuration

Use `strategikon::Epoch` to choose day zero from a scenario at runtime.
`Gregorian<Year>` supplies a fixed January epoch when types and tables
need a compile-time calendar. The industrial modules share a fixed epoch.
The archive layout of their national sets also has fixed capacities.

The last argument of savefile operations accepts a `savefile::Signature`.
Pass the same eight bytes when writing, reading and listing your game's
saves. Omitting the argument preserves the original WWII format.

For a map module, pass the primary terrain filename to `map::lacks` and
`map::intact`. The host provides the two projection planes, chart coverage
and overlap functions declared in [ball.hpp](src/map/ball.hpp). The default
renderer still expects two charts and matching shader constants.

## Larger simulations

Use `strategikon_module(target module)` on a host library to compile engine
sources with the same flags and adapters as the game. For instance, a map
library can add `strategikon_module(worldmap map)` and link zstd.
Modules cover map and terrain, scenario setup, tactical simulation, physics,
units, naval operations, industry (nation), states, peace, research, arsenal,
command and sound. Use either the command module or the Command library.

These modules model industrial warfare. Some need the host to implement
content loaders and policy functions at link time. A host can set
`STRATEGIKON_EPOCH_YEAR` and supply a `STRATEGIKON_INDUSTRY_PROFILE` header.
Keep definitions consistent across all consumers of those types. See the
[game integration](https://github.com/bryfur/the-weight-of-nations/blob/main/src/areas.cmake)
for dependencies and adapters. Standalone checks compile the simulation
modules. The game exercises the linked modules with historical data. The
arsenal module owns catalogue lookups. The host loads equipment data.
Research recommendations and historical content also belong to the host.

[Graphics.cmake](cmake/Graphics.cmake) provides shader compilation, Vulkan
and WebGPU backends and browser support. The host configures SDKs, windowing,
assets, audio decoding dependencies and its own shaders. Existing map and
save format identifiers are retained for compatibility.

## Allocation example

```cpp
#include <strategikon/allocation.hpp>

// Two workers must stay in the warehouse. The workshop needs three.
auto plan = strategikon::allocate({{8, 2}, {0}}, 1, 10, 0,
    [](auto site, int workers) { return site == 1 && workers < 3 ? 10 : 0; },
    [](auto, auto) { return 1; });
// plan.amounts == {5, 3}, plan.flow(0, 1) == 3
```

The planner makes one profitable move at a time up to the supplied budget.
Input order breaks ties, so keep pool order stable for reproducible simulations.
Use this for small groups such as theatres or production lines. The flow
matrix uses space proportional to the square of the number of pools.
