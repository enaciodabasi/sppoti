find_package(PkgConfig REQUIRED)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)

add_library(sppoti_core STATIC
    audio/pipewire_output.cpp
    audio/audio_engine.cpp
    playback/playback_controller.cpp
)

target_include_directories(sppoti_core PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_compile_features(sppoti_core PUBLIC cxx_std_23)
target_compile_options(sppoti_core PRIVATE -Wall -Wextra)
target_link_libraries(sppoti_core PRIVATE PkgConfig::PIPEWIRE)
