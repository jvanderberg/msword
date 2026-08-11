cmake_minimum_required(VERSION 3.25)
project(MicrosoftWordMacPort C CXX)

# Standalone project for the macOS port. Configure with:
#   cmake -S src/port/macos -B build/macos
#   cmake --build build/macos
# The Opus engine targets are added here incrementally as the port
# progresses; word_stub exists to validate the harness pipeline.

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(SDL2 REQUIRED CONFIG)

add_library(word_driver STATIC driver/word_driver.c)
target_include_directories(word_driver PUBLIC driver)

add_executable(word_stub stub/stub_main.c)
target_link_libraries(word_stub PRIVATE word_driver SDL2::SDL2)

# ---- Opus engine ---------------------------------------------------------
# Mirrors the opus_original_engine target in ../../CMakeLists.txt (source
# list, per-file COMPILE_DEFINITIONS, .C-as-C overrides), compiled with the
# win32 shim. Generated inputs come from genresources.sh.

set(MSWORD_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
set(OPUS_GEN_DIR "${MSWORD_ROOT}/build/macos/generated/original")

include(opus_engine_sources.cmake)

add_library(opus_engine STATIC ${OPUS_ENGINE_SOURCES})
target_include_directories(opus_engine PRIVATE
    "${OPUS_GEN_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/win32shim/include"
    "${MSWORD_ROOT}/src/port/original"
    "${MSWORD_ROOT}/src/Opus/wordtech"
    "${MSWORD_ROOT}/src/Opus/lib"
    "${MSWORD_ROOT}/src/Opus/dlg"
    "${MSWORD_ROOT}/src/Opus/resource"
    "${MSWORD_ROOT}/src/Opus"
)
target_compile_definitions(opus_engine PRIVATE
    WIN WIN23 CRLF NONATIVE OPUS_X64 NOMINMAX)
target_compile_options(opus_engine PRIVATE
    -funsigned-char -fms-extensions -w
    -Wno-return-mismatch -Wno-implicit-function-declaration
    -Wno-implicit-int -Wno-int-conversion
    -Wno-incompatible-pointer-types
    -Wno-incompatible-function-pointer-types
    $<$<COMPILE_LANGUAGE:C>:-std=gnu89>
    $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17>
)
