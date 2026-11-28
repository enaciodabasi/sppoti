find_package(GTest REQUIRED)
include(GoogleTest)

foreach(test_name IN ITEMS
    types_test
    ring_buffer_test
    audio_engine_test
    playback_controller_test
    library_db_test
    image_cache_test
    oauth_test
    spotify_api_test
    librespot_source_test
    app_service_test
)
    add_executable(${test_name} core/${test_name}.cpp)
    target_link_libraries(${test_name} PRIVATE sppoti_core sp_bridge GTest::gtest_main)
    target_compile_options(${test_name} PRIVATE -Wall -Wextra)
    gtest_discover_tests(${test_name})
endforeach()
