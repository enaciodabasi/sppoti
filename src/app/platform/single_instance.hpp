#pragma once

#include <QObject>
#include <QSocketNotifier>
#include <filesystem>
#include <string>

namespace sppoti::app {

class SingleInstanceGuard : public QObject {
    Q_OBJECT

public:
    explicit SingleInstanceGuard(const std::string& app_name = "sppoti", QObject* parent = nullptr);
    ~SingleInstanceGuard() override;

    bool tryActivateExisting() const;
    bool startListening();
    std::filesystem::path socketPath() const { return socket_path_; }

signals:
    void activateRequested();

private:
    std::filesystem::path socket_path_;
    int listen_fd_{-1};
    QSocketNotifier* notifier_{nullptr};
};

}  // namespace sppoti::app
