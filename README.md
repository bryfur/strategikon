# Strategikon

Strategikon is a C++20 engine for real-time grand strategy games.
[The Weight of Nations](https://github.com/bryfur/the-weight-of-nations)
uses its simulation, map, renderer and sound modules. The smaller
[Archipelago](examples/archipelago.cpp) example runs a coastguard simulation
starting in 1680 with no map assets or WWII game checkout.

## Build and test

Use CMake 3.22 or newer, GCC or Clang, and zstd development headers.
To skip the industrial simulation compile checks, configure with
`-DSTRATEGIKON_CHECK_MODULES=OFF`. Five tests still build. The default suite also reads a synthetic map, checks
truncated input and forces each simulation library into a separate link with
only its declared dependencies.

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

## Standalone simulation libraries

Each name below is a CMake target under `Strategikon::`. Link only the
modules you need. For example, `Strategikon::Navy` brings in
`Strategikon::Map` and zstd. No historical game checkout is required.

| Target | Provides | Other simulation targets |
| --- | --- | --- |
| Arsenal | Equipment design and catalogue lookups | |
| Map | Terrain, vector maps, weather and projection | |
| Nation | Industrial economy and production queue | |
| Navy | Fleets, merchant routes and port access | Map |
| Peace | Negotiations and settlement | States |
| Physics | Movement, flight and damage | |
| Research | Research projects | |
| Scenario | Tactical field setup | Map, Sim |
| Sim | Battles and company catalogues | |
| States | Government and diplomacy | |
| Units | Unit positions and roads | Physics, Map, Sim |

The [port example](examples/port) is an independent CMake application.
It starts in 1680, registers a power and a company, and builds cutters.

```sh
cmake -S examples/port -B port-build -DBUILD_TESTING=OFF
cmake --build port-build --target port
./port-build/port
```

## Production

[Production recipes](include/strategikon/production.hpp) need only the
header target. Assign your own resource IDs, including labour or machine
time, and pass stocks and a recipe to `strategikon::production::run`.
Each call makes as many whole batches as the inputs, output space and
capacity permit. Outputs are available immediately. Call lines in a stable
priority order and replenish per-turn budgets before the next turn.
Invalid recipes leave stocks unchanged. An input and output may share a
resource ID, but repeated IDs on the same side are invalid.

The optional Nation module retains fixed industrial categories and save
layouts. Its ammunition and equipment lines use the same stock constraint
in thousandths. A host supplies its own economic data and decisions.

## Game configuration

Use `strategikon::Epoch` for runtime scenario dates. For modules that
share a fixed calendar, set `STRATEGIKON_EPOCH_YEAR` on the
`strategikon` interface target before building. Keep definitions consistent
across all consumers. Call `sim::define` before creating battles or worker
threads to replace the minimal starting catalogue.

The default [profile](include/strategikon/profile.hpp) uses STK file tags,
the STRATEGIKON_ environment prefix and day zero for borders. A host can
select its own header with `STRATEGIKON_PROFILE`. The default save signature
has changed. To read older files use the original seven characters
`WW2SAVE` followed by a newline as the last argument to savefile operations.
The Weight of Nations retains those bytes through its profile.

The standalone map reads one terrain file and one vector file per chart.
Its two reference planes centre on the equator. The renderer assumes two
charts with corresponding shader constants. Set the primary terrain
filename when using `map::lacks` and `map::intact`.

## Custom host adapters

Use `strategikon_module(target module)` to compile the same sources with
your own adapters in place of [standalone defaults](src/defaults). For
example, the game supplies its chart boundaries, extra towns and railways,
historical staff reports, strait rules and legacy save migrations.
Use one implementation of each module in a program. Host loaders, scenario
data, reports and historical decisions remain game responsibilities.

The [game integration](https://github.com/bryfur/the-weight-of-nations/blob/main/src/areas.cmake)
shows how to set an industry profile, trade and weather policies, a labour
cost per hour and embedded company tables for a native or browser build.

[Graphics.cmake](cmake/Graphics.cmake) provides shader compilation, Vulkan
and WebGPU backends and browser support. The host configures SDKs, windowing,
assets, audio decoding dependencies and its own shaders.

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
