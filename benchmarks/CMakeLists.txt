include(FetchContent)

# Pinned. The app binary does not link this. Dev ctest excludes the benchmark label.
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
set(BENCHMARK_INSTALL_DOCS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    googlebenchmark
    URL https://github.com/google/benchmark/archive/refs/tags/v1.9.4.tar.gz
    URL_HASH SHA256=b334658edd35efcf06a99d9be21e4e93e092bd5f95074c1673d5c8705d95c104
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(googlebenchmark)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)
pkg_check_modules(JPEG REQUIRED IMPORTED_TARGET libjpeg)

add_executable(sppoti_bench
    fixtures.cpp
    bench_main.cpp
    bench_ring_buffer.cpp
    bench_library_db.cpp
    bench_lyrics.cpp
    bench_accent.cpp
    bench_image_cache.cpp
    bench_playback.cpp
    bench_app_service.cpp
    bench_spotify_parse.cpp
    bench_soloist_ws.cpp
)
target_include_directories(sppoti_bench PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(sppoti_bench PRIVATE
    sppoti_core
    benchmark::benchmark
    PkgConfig::PNG
    PkgConfig::JPEG
)
target_compile_options(sppoti_bench PRIVATE -Wall -Wextra -Wpedantic)
if(SPPOTI_ENABLE_LIBRESPOT)
    target_link_libraries(sppoti_bench PRIVATE sp_bridge)
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(sppoti_bench_qt
    fixtures.cpp
    bench_qt_main.cpp
    bench_widgets.cpp
)
target_include_directories(sppoti_bench_qt PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(sppoti_bench_qt PRIVATE
    sppoti_ui
    benchmark::benchmark
    PkgConfig::PNG
    PkgConfig::JPEG
)
target_compile_options(sppoti_bench_qt PRIVATE -Wall -Wextra -Wpedantic)
if(SPPOTI_ENABLE_LIBRESPOT)
    target_link_libraries(sppoti_bench_qt PRIVATE sp_bridge)
endif()

# Short iteration budget so a labeled ctest run finishes.
# A real sample is the binary with its default min time:
#   ./build/bench/benchmarks/sppoti_bench --benchmark_out=bench.json
#   QT_QPA_PLATFORM=xcb ./build/bench/benchmarks/sppoti_bench_qt --benchmark_filter=resources/
add_test(NAME sppoti_bench COMMAND sppoti_bench --benchmark_min_time=0.05s)
set_tests_properties(sppoti_bench PROPERTIES LABELS benchmark)
add_test(NAME sppoti_bench_qt COMMAND sppoti_bench_qt --benchmark_min_time=0.05s)
set_tests_properties(sppoti_bench_qt PROPERTIES
    LABELS benchmark
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=generic"
)
