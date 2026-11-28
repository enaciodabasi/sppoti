find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 DBus QmlWorkerScript)
qt_standard_project_setup()

add_library(sppoti_models STATIC
    models/player_bridge.cpp
    models/library_bridge.cpp
    models/track_list_model.cpp
    models/queue_list_model.cpp
    models/art_image_provider.cpp
    platform/mpris_adapter.cpp
)
set_target_properties(sppoti_models PROPERTIES AUTOMOC ON)
target_include_directories(sppoti_models PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(sppoti_models PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QmlWorkerScript
    Qt6::DBus
    sppoti_core
)
target_compile_options(sppoti_models PRIVATE -Wall -Wextra)

set(WORKERSCRIPT_SRC "${CMAKE_CURRENT_BINARY_DIR}/workerscriptplugin.cpp")
file(GENERATE OUTPUT "${WORKERSCRIPT_SRC}" CONTENT "
#include <QQmlEngineExtensionPlugin>

extern void qml_register_types_QtQml_WorkerScript();

class QtQmlWorkerScriptPlugin : public QQmlEngineExtensionPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlEngineExtensionInterface_iid)
public:
    using QQmlEngineExtensionPlugin::QQmlEngineExtensionPlugin;
    void initializeEngine(QQmlEngine *, const char *) override {
        qml_register_types_QtQml_WorkerScript();
    }
};

#include \"workerscriptplugin.moc\"
")

add_library(workerscriptplugin MODULE "${WORKERSCRIPT_SRC}")
set_target_properties(workerscriptplugin PROPERTIES
    AUTOMOC ON
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml_imports/QtQml/WorkerScript"
)
target_link_libraries(workerscriptplugin PRIVATE Qt6::Core Qt6::Qml Qt6::QmlWorkerScript)

file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/qml_imports/QtQml/WorkerScript/qmldir" CONTENT "module QtQml.WorkerScript
plugin workerscriptplugin
classname QtQmlWorkerScriptPlugin
")

add_executable(sppoti main.cpp)
add_dependencies(sppoti workerscriptplugin)
target_compile_definitions(sppoti PRIVATE SPPOTI_QML_IMPORT_DIR="${CMAKE_BINARY_DIR}/qml_imports")
qt_add_qml_module(sppoti
    URI sppoti
    VERSION 1.0
    RESOURCE_PREFIX "/qt/qml"
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/sppoti_qml"
    QML_FILES
        qml/Theme.qml
        qml/Main.qml
        qml/Sidebar.qml
        qml/TrackTableView.qml
        qml/SearchView.qml
        qml/NowPlayingBar.qml
        qml/QueueDrawer.qml
        qml/LoginOverlay.qml
        qml/ErrorBanner.qml
)

target_link_libraries(sppoti PRIVATE
    sppoti_models
    Qt6::QuickControls2
    Qt6::DBus
)
if(SPPOTI_ENABLE_LIBRESPOT)
    target_link_libraries(sppoti PRIVATE sp_bridge)
endif()
target_compile_options(sppoti PRIVATE -Wall -Wextra)
