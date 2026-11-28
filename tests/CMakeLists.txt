find_package(GTest REQUIRED)
include(GoogleTest)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick Test DBus)

set(SPPOTI_CORE_TESTS
    types_test
    ring_buffer_test
    audio_engine_test
    playback_controller_test
    library_db_test
    image_cache_test
    oauth_test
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

add_executable(qml_smoke_test
    app/qml_smoke_test.cpp
)
set_target_properties(qml_smoke_test PROPERTIES AUTOMOC ON)
target_include_directories(qml_smoke_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_compile_definitions(qml_smoke_test PRIVATE SPPOTI_QML_IMPORT_DIR="${CMAKE_BINARY_DIR}/qml_imports")
target_link_libraries(qml_smoke_test PRIVATE
    sppoti_models
    Qt6::Test
    Qt6::Qml
    Qt6::Quick
    GTest::gtest
)
if(SPPOTI_ENABLE_LIBRESPOT)
    target_link_libraries(qml_smoke_test PRIVATE sp_bridge)
endif()
add_dependencies(qml_smoke_test workerscriptplugin)
target_compile_options(qml_smoke_test PRIVATE -Wall -Wextra)
gtest_discover_tests(qml_smoke_test)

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
