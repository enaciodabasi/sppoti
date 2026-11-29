cmake_minimum_required(VERSION 3.24)
project(sppoti VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()
option(SPPOTI_ENABLE_LIBRESPOT "Build in-process Rust librespot playback backend" ON)
option(SPPOTI_ENABLE_BENCHMARKS "Build Release microbenchmarks (Google Benchmark)" OFF)

if(SPPOTI_ENABLE_LIBRESPOT)
    find_program(CARGO_EXECUTABLE cargo REQUIRED)

    set(SP_PROFILE debug)
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        set(SP_PROFILE release)
        set(SP_FLAGS --release)
    endif()
    set(SP_BRIDGE_LIB "${CMAKE_SOURCE_DIR}/crates/sp_bridge/target/${SP_PROFILE}/libsp_bridge.a")

    add_custom_command(
        OUTPUT "${SP_BRIDGE_LIB}"
        COMMAND "${CARGO_EXECUTABLE}" build --manifest-path "${CMAKE_SOURCE_DIR}/crates/sp_bridge/Cargo.toml" ${SP_FLAGS}
        DEPENDS "${CMAKE_SOURCE_DIR}/crates/sp_bridge/Cargo.toml" "${CMAKE_SOURCE_DIR}/crates/sp_bridge/src/lib.rs" "${CMAKE_SOURCE_DIR}/crates/sp_bridge/src/sink.rs"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    )
    add_custom_target(sp_bridge_build DEPENDS "${SP_BRIDGE_LIB}")

    add_library(sp_bridge STATIC IMPORTED GLOBAL)
    set_target_properties(sp_bridge PROPERTIES
        IMPORTED_LOCATION "${SP_BRIDGE_LIB}"
        INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/crates/sp_bridge/include"
        INTERFACE_LINK_LIBRARIES "ssl;crypto;dl;pthread;m"
    )
    add_dependencies(sp_bridge sp_bridge_build)
endif()

add_subdirectory(src/core)
add_subdirectory(src/app)
add_subdirectory(tests)
if(SPPOTI_ENABLE_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
