#include "app/platform/single_instance.hpp"

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>

namespace sppoti::app {

namespace fs = std::filesystem;

namespace {

fs::path computeSocketPath(const std::string& app_name) {
    if (const char* xdg = std::getenv("XDG_RUNTIME_DIR"); xdg && *xdg) {
        return fs::path(xdg) / (app_name + ".sock");
    }
    return fs::temp_directory_path() / (app_name + "-" + std::to_string(::getuid()) + ".sock");
}

bool fillSockAddr(const fs::path& path, sockaddr_un& addr) {
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    const std::string s = path.string();
    if (s.size() >= sizeof(addr.sun_path)) return false;
    std::memcpy(addr.sun_path, s.c_str(), s.size() + 1);
    return true;
}

}  // namespace

SingleInstanceGuard::SingleInstanceGuard(const std::string& app_name, QObject* parent)
    : QObject(parent), socket_path_(computeSocketPath(app_name)) {}

SingleInstanceGuard::~SingleInstanceGuard() {
    if (notifier_) {
        notifier_->setEnabled(false);
        delete notifier_;
        notifier_ = nullptr;
    }
    if (listen_fd_ >= 0) {
        ::close(listen_fd_);
        listen_fd_ = -1;
        std::error_code ec;
        fs::remove(socket_path_, ec);
    }
}

bool SingleInstanceGuard::tryActivateExisting() const {
    sockaddr_un addr{};
    if (!fillSockAddr(socket_path_, addr)) return false;

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;

    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
        const char msg[] = "RAISE\n";
        [[maybe_unused]] const ssize_t n = ::write(fd, msg, sizeof(msg) - 1);
        ::close(fd);
        return true;
    }
    ::close(fd);
    return false;
}

bool SingleInstanceGuard::startListening() {
    sockaddr_un addr{};
    if (!fillSockAddr(socket_path_, addr)) return false;

    std::error_code ec;
    fs::remove(socket_path_, ec);

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;

    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(fd, 4) != 0) {
        ::close(fd);
        return false;
    }

    listen_fd_ = fd;
    notifier_ = new QSocketNotifier(listen_fd_, QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this, [this]() {
        while (true) {
            const int client = ::accept4(listen_fd_, nullptr, nullptr, SOCK_CLOEXEC);
            if (client < 0) break;
            char buf[32];
            [[maybe_unused]] const ssize_t n = ::read(client, buf, sizeof(buf));
            ::close(client);
            emit activateRequested();
        }
    });
    return true;
}

}  // namespace sppoti::app
