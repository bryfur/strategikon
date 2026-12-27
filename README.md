# Strategikon

A C++20 grand strategy engine under development. Its first game is
[The Weight of Nations](https://github.com/bryfur/the-weight-of-nations).

The first module is a deterministic resource allocator. Games supply the value
of one more batch at a location and the cost of moving it. Strategikon chooses
transfers, respects reserves, and reports net flows and competing destinations.
The game owns the rules that give those numbers meaning.

## Build and test

A C++20 compiler and CMake 3.22 or later are sufficient.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Use in a game

Add this directory with CMake's add_subdirectory or FetchContent and link
`Strategikon::Strategikon`. The library is currently header-only.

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
