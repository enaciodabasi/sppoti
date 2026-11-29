find_package(PkgConfig REQUIRED)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)
pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)
pkg_check_modules(JPEG REQUIRED IMPORTED_TARGET libjpeg)
pkg_check_modules(CRYPTO REQUIRED IMPORTED_TARGET libcrypto)
pkg_check_modules(SECRET REQUIRED IMPORTED_TARGET libsecret-1)
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
pkg_check_modules(NLOHMANN_JSON REQUIRED IMPORTED_TARGET nlohmann_json)

add_library(sppoti_core STATIC
    audio/pipewire_output.cpp
    audio/audio_engine.cpp
    audio/soloist_backend.cpp
    playback/playback_controller.cpp
    cache/library_db.cpp
    cache/accent_color.cpp
    cache/image_cache.cpp
    auth/libsecret_store.cpp
    auth/oauth_client.cpp
    api/curl_http_client.cpp
    api/lrclib_client.cpp
    api/spotify_api.cpp
    app_service.cpp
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
    PkgConfig::SECRET
    PkgConfig::CURL
    PkgConfig::NLOHMANN_JSON
)
if(SPPOTI_ENABLE_LIBRESPOT)
    target_sources(sppoti_core PRIVATE audio/librespot_source.cpp)
    target_compile_definitions(sppoti_core PUBLIC SPPOTI_ENABLE_LIBRESPOT=1)
    target_link_libraries(sppoti_core PUBLIC sp_bridge)
endif()
