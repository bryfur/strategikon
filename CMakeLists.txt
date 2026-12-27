cmake_minimum_required(VERSION 3.22)
project(Strategikon VERSION 0.2.0 LANGUAGES C CXX)

add_library(strategikon INTERFACE)
add_library(Strategikon::Strategikon ALIAS strategikon)
target_include_directories(strategikon INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(strategikon INTERFACE cxx_std_20)

include(cmake/Graphics.cmake)
include(src/maths/maths.cmake)
add_library(Strategikon::Math ALIAS maths)

# Compile a module together with the host's policy and content adapters.
# Sources stay private, including for static libraries used by multiple programs.
function(strategikon_module target module)
  file(GLOB sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/${module}/*.cpp")
  if(NOT sources)
    message(FATAL_ERROR "Unknown Strategikon module: ${module}")
  endif()
  target_sources(${target} PRIVATE ${sources})
  target_link_libraries(${target} PUBLIC Strategikon::Strategikon Strategikon::Math)
endfunction()

add_library(strategikon_runtime STATIC src/runtime/savefile.cpp)
add_library(Strategikon::Runtime ALIAS strategikon_runtime)
target_link_libraries(strategikon_runtime PUBLIC Strategikon::Strategikon)

if(PROJECT_IS_TOP_LEVEL)
  include(CTest)
  if(BUILD_TESTING)
    add_executable(strategikon_tests tests/allocation.cpp)
    target_link_libraries(strategikon_tests PRIVATE Strategikon::Strategikon)
    add_test(NAME allocation COMMAND strategikon_tests)
  endif()
endif()

# The planner is also usable on its own, without the industrial rules.
add_library(strategikon_command STATIC EXCLUDE_FROM_ALL)
strategikon_module(strategikon_command command)
add_library(Strategikon::Command ALIAS strategikon_command)

if(PROJECT_IS_TOP_LEVEL AND BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(core_tests tests/core.cpp)
  target_link_libraries(core_tests PRIVATE Strategikon::Runtime Strategikon::Math Threads::Threads)
  add_test(NAME core COMMAND core_tests)
  add_executable(archipelago examples/archipelago.cpp)
  target_link_libraries(archipelago PRIVATE Strategikon::Runtime Strategikon::Command)
  add_test(NAME archipelago COMMAND archipelago)

  # Compile the industrial rule modules without a game checkout. A host game
  # provides the content adapters at final link time.
  option(STRATEGIKON_CHECK_MODULES "Compile industrial modules (requires zstd headers)" ON)
  if(STRATEGIKON_CHECK_MODULES)
    find_path(ZSTD_INCLUDE_DIR zstd.h REQUIRED)
    foreach(module arsenal map nation navy peace physics research scenario sim states units)
      add_library(check_${module} OBJECT)
      strategikon_module(check_${module} ${module})
      target_include_directories(check_${module} PRIVATE ${ZSTD_INCLUDE_DIR})
    endforeach()
  endif()
endif()
