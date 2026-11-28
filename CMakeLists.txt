cmake_minimum_required(VERSION 3.16)
project(ytmp VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler flags
add_compile_options(-Wall -Wextra -pedantic -Wno-unused-parameter)

# Find Threads
find_package(Threads REQUIRED)

# Find Curses / NCurses
find_package(Curses REQUIRED)
include_directories(${CURSES_INCLUDE_DIRS})

# Include directories
include_directories(include)

# Core library sources
set(CORE_SOURCES
    src/common/json.cpp
    src/common/subprocess.cpp
    src/common/logger.cpp
    src/config/toml.cpp
    src/config/config.cpp
    src/cache/cache_manager.cpp
    src/playlist/playlist_fetcher.cpp
    src/downloader/downloader.cpp
    src/player/mpv_controller.cpp
    src/visualizer/audio_analyzer.cpp
    src/visualizer/visualizer_renderer.cpp
    src/ui/ncurses_ui.cpp
)

add_library(ytmp_core STATIC ${CORE_SOURCES})
target_link_libraries(ytmp_core PUBLIC
    Threads::Threads
    ${CURSES_LIBRARIES}
)

# Main executable
add_executable(ytmp src/main.cpp)
target_link_libraries(ytmp PRIVATE ytmp_core)

# Tests
enable_testing()

set(TEST_SOURCES
    tests/test_main.cpp
    tests/test_json.cpp
    tests/test_config.cpp
    tests/test_playlist.cpp
    tests/test_cache.cpp
    tests/test_fft.cpp
)

add_executable(ytmp_tests ${TEST_SOURCES})
target_link_libraries(ytmp_tests PRIVATE ytmp_core)

add_test(NAME AllTests COMMAND ytmp_tests)
