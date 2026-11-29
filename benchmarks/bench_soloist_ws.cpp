#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string_view>
#include <thread>
#include <vector>

#include "core/audio/soloist_backend.hpp"
#include "fixtures.hpp"

namespace sppoti::bench {
namespace {

class MockSoloist {
public:
    MockSoloist() {
        listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        int opt = 1;
        ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = 0;
        ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
        if (::bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
            ::listen(listen_fd_, 1) != 0) {
            return;
        }
        socklen_t len = sizeof(addr);
        ::getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&addr), &len);
        port_ = ntohs(addr.sin_port);
        thread_ = std::thread([this] { run(); });
    }

    ~MockSoloist() {
        stop_.store(true, std::memory_order_release);
        if (listen_fd_ >= 0) ::shutdown(listen_fd_, SHUT_RDWR);
        if (thread_.joinable()) thread_.join();
        if (client_fd_ >= 0) ::close(client_fd_);
        if (listen_fd_ >= 0) ::close(listen_fd_);
    }

    uint16_t port() const { return port_; }

private:
    bool read_exact(int fd, uint8_t* buf, size_t n) {
        size_t got = 0;
        while (got < n && !stop_.load(std::memory_order_acquire)) {
            const ssize_t k = ::recv(fd, buf + got, n - got, 0);
            if (k == 0) return false;
            if (k < 0) {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
                return false;
            }
            got += static_cast<size_t>(k);
        }
        return got == n;
    }

    bool send_text(int fd, std::string_view text) {
        std::vector<uint8_t> frame;
        frame.reserve(text.size() + 4);
        frame.push_back(0x81);
        if (text.size() < 126) {
            frame.push_back(static_cast<uint8_t>(text.size()));
        } else {
            frame.push_back(126);
            frame.push_back(static_cast<uint8_t>((text.size() >> 8) & 0xFF));
            frame.push_back(static_cast<uint8_t>(text.size() & 0xFF));
        }
        frame.insert(frame.end(), text.begin(), text.end());
        size_t sent = 0;
        while (sent < frame.size()) {
            const ssize_t k = ::send(fd, frame.data() + sent, frame.size() - sent, MSG_NOSIGNAL);
            if (k <= 0) return false;
            sent += static_cast<size_t>(k);
        }
        return true;
    }

    void run() {
        const int fd = ::accept(listen_fd_, nullptr, nullptr);
        if (fd < 0) return;
        client_fd_ = fd;
        int one = 1;
        ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        timeval tv{.tv_sec = 0, .tv_usec = 200000};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

        std::string req;
        while (!stop_.load(std::memory_order_acquire) &&
               req.find("\r\n\r\n") == std::string::npos && req.size() < 4096) {
            char ch = 0;
            const ssize_t k = ::recv(fd, &ch, 1, 0);
            if (k == 1) {
                req.push_back(ch);
                continue;
            }
            if (k < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
            return;
        }
        constexpr std::string_view kResp =
            "HTTP/1.1 101 Switching Protocols\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n\r\n";
        if (::send(fd, kResp.data(), kResp.size(), MSG_NOSIGNAL) < 0) return;

        while (!stop_.load(std::memory_order_acquire)) {
            uint8_t hdr[2]{};
            if (!read_exact(fd, hdr, 2)) return;
            const uint8_t opcode = hdr[0] & 0x0F;
            const bool masked = (hdr[1] & 0x80) != 0;
            size_t len = hdr[1] & 0x7F;
            if (len == 126) {
                uint8_t ext[2]{};
                if (!read_exact(fd, ext, 2)) return;
                len = (static_cast<size_t>(ext[0]) << 8) | ext[1];
            } else if (len == 127) {
                uint8_t ext[8]{};
                if (!read_exact(fd, ext, 8)) return;
                len = 0;
                for (uint8_t b : ext) len = (len << 8) | b;
            }
            uint8_t mask[4]{};
            if (masked && !read_exact(fd, mask, 4)) return;
            std::vector<uint8_t> payload(len);
            if (len > 0 && !read_exact(fd, payload.data(), len)) return;
            if (opcode == 0x8) return;
            if (opcode != 0x1) continue;
            ::setsockopt(fd, IPPROTO_TCP, TCP_QUICKACK, &one, sizeof(one));
            if (!send_text(fd, R"({"type":"playback_state","status":"playing"})")) return;
            if (!send_text(fd, R"({"type":"playback_state","status":"stopped"})")) return;
        }
    }

    int listen_fd_{-1};
    int client_fd_{-1};
    uint16_t port_{0};
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

void BM_FrameRoundTrip(benchmark::State& state) {
    MockSoloist server;
    if (server.port() == 0) {
        state.SkipWithError("mock listen failed");
        return;
    }
    core::SoloistPlaybackBackend backend(
        core::SoloistConfig{.host = "127.0.0.1", .port = server.port()});

    std::mutex mutex;
    std::condition_variable cv;
    int ended = 0;
    backend.set_on_track_ended([&] {
        std::lock_guard lock(mutex);
        ++ended;
        cv.notify_one();
    });
    auto wait_until = [&](int target) {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, std::chrono::seconds(2), [&] { return ended >= target; });
    };

    constexpr std::string_view kUri = "spotify:track:bench";
    if (!backend.play(kUri, 0) || !wait_until(1)) {
        state.SkipWithError("soloist warmup failed");
        return;
    }
    int target = 1;
    for (auto _ : state) {
        ++target;
        if (!backend.play(kUri, 0) || !wait_until(target)) {
            state.SkipWithError("soloist round trip failed");
            return;
        }
    }
}
BENCHMARK(BM_FrameRoundTrip)->Name("soloist/frame_round_trip");

}  // namespace
}  // namespace sppoti::bench
