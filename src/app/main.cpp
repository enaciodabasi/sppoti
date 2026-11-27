#include <QGuiApplication>
#include <QQmlApplicationEngine>

#include "core/types.hpp"
#include "sp_bridge.h"

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    QQmlApplicationEngine engine;
    Q_UNUSED(engine);
    (void)sppoti::core::StateSnapshot{};
    if (SpBridgeHandle* bridge = sp_bridge_create("/tmp/sppoti", nullptr, nullptr, nullptr)) {
        sp_bridge_destroy(bridge);
    }
    return 0;
}
