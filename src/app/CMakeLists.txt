find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 DBus)
qt_standard_project_setup()

add_library(sppoti_models STATIC
    models/player_bridge.cpp
    models/library_bridge.cpp
    models/track_list_model.cpp
    models/queue_list_model.cpp
    models/art_image_provider.cpp
)
set_target_properties(sppoti_models PROPERTIES AUTOMOC ON)
target_include_directories(sppoti_models PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(sppoti_models PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    sppoti_core
)
target_compile_options(sppoti_models PRIVATE -Wall -Wextra)

add_executable(sppoti main.cpp)
target_link_libraries(sppoti PRIVATE
    sppoti_models
    Qt6::QuickControls2
    Qt6::DBus
    sp_bridge
)
target_compile_options(sppoti PRIVATE -Wall -Wextra)
