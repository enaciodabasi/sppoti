find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 DBus)
qt_standard_project_setup()
add_executable(sppoti main.cpp)
target_link_libraries(sppoti PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus sppoti_core sp_bridge)
target_compile_options(sppoti PRIVATE -Wall -Wextra)
