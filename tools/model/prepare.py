#!/usr/bin/env python3
"""Make SenseNova-Decision's sources build llama-server: prepare.py SOURCES

Its authors ship the server's code but build only a program that answers one question after another. This adds the
target as upstream llama.cpp 8c447d583 has it, without the chat pages, lets Vulkan take the place of CUDA, and has
questions about one situation read that situation once (DECISION_SHARE=0 in the environment: each reads it anew)."""
import pathlib, sys

root = pathlib.Path(sys.argv[1])
def change(name, *pairs):
    path = root / name
    text = path.read_text()
    for old, new in pairs:
        if new in text: continue
        if text.count(old) != 1: sys.exit(f"{name}: not the revision this was written for ({text.count(old)} times: {old[:60]!r})")
        text = text.replace(old, new)
    path.write_text(text)

change("CMakeLists.txt",
    ('elseif(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")', 'elseif(DECISION_VULKAN)\n    set(GGML_VULKAN ON)\nelseif(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")'))
change("src/llama.cpp/tools/server/server-decision.h",
    ('    bool can_share_prompt() const {\n        return false;', '    bool can_share_prompt() const {\n        const char * share = std::getenv("DECISION_SHARE");\n        return type == COMMON_DECISION_TYPE_SENSENOVA_DECISION && !(share && *share == \'0\');'),
    ('#include <algorithm>\n#include <functional>', '#include <algorithm>\n#include <cstdlib>\n#include <functional>'))
change("src/llama.cpp/tools/server/CMakeLists.txt",
    ('add_executable(sensenova-decision-infer sensenova-decision-infer.cpp)', '''file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/ui.h "#pragma once\\n#include <string>\\n#include <vector>\\nstruct llama_ui_asset { std::string name; };\\ninline std::vector<llama_ui_asset> llama_ui_get_assets() { return {}; }\\n")
add_executable(llama-server main.cpp server.cpp server-connect.cpp server-http.cpp server-models.cpp server-models-sched.cpp)
target_include_directories(llama-server PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR} ../mtmd ${PROJECT_SOURCE_DIR})
target_link_libraries(llama-server PRIVATE server-context cpp-httplib ${CMAKE_THREAD_LIBS_INIT})
target_compile_features(llama-server PRIVATE cxx_std_17)

add_executable(sensenova-decision-infer sensenova-decision-infer.cpp)'''))
