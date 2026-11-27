find_package(PkgConfig REQUIRED)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)
pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)
pkg_check_modules(JPEG REQUIRED IMPORTED_TARGET libjpeg)
pkg_check_modules(CRYPTO REQUIRED IMPORTED_TARGET libcrypto)

add_library(sppoti_core STATIC
    audio/pipewire_output.cpp
    audio/audio_engine.cpp
    playback/playback_controller.cpp
    cache/library_db.cpp
    cache/accent_color.cpp
    cache/image_cache.cpp
)

target_include_directories(sppoti_core PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_compile_features(sppoti_core PUBLIC cxx_std_23)
target_compile_options(sppoti_core PRIVATE -Wall -Wextra)
target_link_libraries(sppoti_core PRIVATE
    PkgConfig::PIPEWIRE
    PkgConfig::SQLITE3
    PkgConfig::PNG
    PkgConfig::JPEG
    PkgConfig::CRYPTO
)
