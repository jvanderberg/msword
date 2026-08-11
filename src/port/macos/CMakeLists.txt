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
