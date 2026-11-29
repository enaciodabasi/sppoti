find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets DBus)
qt_standard_project_setup()

add_library(sppoti_models STATIC
    models/player_bridge.cpp
    models/library_bridge.cpp
    models/track_list_model.cpp
    models/queue_list_model.cpp
    models/art_image_loader.cpp
    platform/mpris_adapter.cpp
    platform/single_instance.cpp
    platform/soloist_updater.cpp
)
set_target_properties(sppoti_models PROPERTIES AUTOMOC ON)
target_include_directories(sppoti_models PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(sppoti_models PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    sppoti_core
)
target_compile_options(sppoti_models PRIVATE -Wall -Wextra)

add_library(sppoti_ui STATIC
    ui/theme.cpp
    ui/icons.cpp
    ui/scrub_slider.cpp
    ui/track_item_delegate.cpp
    ui/sidebar.cpp
    ui/home_view.cpp
    ui/track_table_view.cpp
    ui/search_view.cpp
    ui/lyrics_view.cpp
    ui/now_playing_bar.cpp
    ui/queue_drawer.cpp
    ui/error_banner.cpp
    ui/login_overlay.cpp
    ui/main_window.cpp
)
set_target_properties(sppoti_ui PROPERTIES AUTOMOC ON)
target_include_directories(sppoti_ui PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(sppoti_ui PUBLIC
    sppoti_models
    Qt6::Widgets
)
target_compile_options(sppoti_ui PRIVATE -Wall -Wextra)

add_executable(sppoti main.cpp)
target_link_libraries(sppoti PRIVATE
    sppoti_ui
    sppoti_models
    Qt6::Widgets
    Qt6::DBus
)
if(SPPOTI_ENABLE_LIBRESPOT)
    target_link_libraries(sppoti PRIVATE sp_bridge)
endif()
target_compile_options(sppoti PRIVATE -Wall -Wextra)
