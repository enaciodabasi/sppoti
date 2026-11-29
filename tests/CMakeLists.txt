find_package(GTest REQUIRED)
include(GoogleTest)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Test DBus)

set(SPPOTI_CORE_TESTS
    types_test
    ring_buffer_test
    audio_engine_test
    playback_controller_test
    library_db_test
    image_cache_test
    oauth_test
    lrclib_client_test
    spotify_api_test
    soloist_backend_test
    app_service_test
)
if(SPPOTI_ENABLE_LIBRESPOT)
    list(APPEND SPPOTI_CORE_TESTS librespot_source_test)
endif()

foreach(test_name IN ITEMS ${SPPOTI_CORE_TESTS})
    add_executable(${test_name} core/${test_name}.cpp)
    target_link_libraries(${test_name} PRIVATE sppoti_core GTest::gtest_main)
    if(SPPOTI_ENABLE_LIBRESPOT)
        target_link_libraries(${test_name} PRIVATE sp_bridge)
    endif()
    target_compile_options(${test_name} PRIVATE -Wall -Wextra)
    gtest_discover_tests(${test_name})
endforeach()

add_executable(models_test
    app/models_test.cpp
)
set_target_properties(models_test PROPERTIES AUTOMOC ON)
target_include_directories(models_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(models_test PRIVATE
    sppoti_models
    Qt6::Test
    GTest::gtest
)
if(SPPOTI_ENABLE_LIBRESPOT)
    target_link_libraries(models_test PRIVATE sp_bridge)
endif()
target_compile_options(models_test PRIVATE -Wall -Wextra)
gtest_discover_tests(models_test)

add_executable(widgets_smoke_test
    app/widgets_smoke_test.cpp
)
set_target_properties(widgets_smoke_test PROPERTIES AUTOMOC ON)
target_include_directories(widgets_smoke_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(widgets_smoke_test PRIVATE
    sppoti_ui
    sppoti_models
    Qt6::Widgets
    Qt6::Test
    GTest::gtest
)
if(SPPOTI_ENABLE_LIBRESPOT)
    target_link_libraries(widgets_smoke_test PRIVATE sp_bridge)
endif()
target_compile_options(widgets_smoke_test PRIVATE -Wall -Wextra)
gtest_discover_tests(widgets_smoke_test)

add_executable(mpris_adapter_test
    app/mpris_adapter_test.cpp
)
set_target_properties(mpris_adapter_test PROPERTIES AUTOMOC ON)
target_include_directories(mpris_adapter_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(mpris_adapter_test PRIVATE
    sppoti_models
    Qt6::Test
    Qt6::DBus
    GTest::gtest
)
if(SPPOTI_ENABLE_LIBRESPOT)
    target_link_libraries(mpris_adapter_test PRIVATE sp_bridge)
endif()
target_compile_options(mpris_adapter_test PRIVATE -Wall -Wextra)
gtest_discover_tests(mpris_adapter_test)

add_executable(soloist_updater_test
    app/soloist_updater_test.cpp
)
target_include_directories(soloist_updater_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(soloist_updater_test PRIVATE
    sppoti_models
    Qt6::Core
    GTest::gtest
)
if(SPPOTI_ENABLE_LIBRESPOT)
    target_link_libraries(soloist_updater_test PRIVATE sp_bridge)
endif()
target_compile_options(soloist_updater_test PRIVATE -Wall -Wextra)
gtest_discover_tests(soloist_updater_test)
