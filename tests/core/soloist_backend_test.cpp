#include "core/audio/soloist_backend.hpp"

#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <vector>

namespace sppoti::core {
namespace {

class MockSoloistWsServer {
public:
    MockSoloistWsServer() {
        listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        int opt = 1;
        ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = 0;
        inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
        EXPECT_EQ(::bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)), 0);
        EXPECT_EQ(::listen(listen_fd_, 1), 0);
        socklen_t len = sizeof(addr);
        EXPECT_EQ(::getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&addr), &len), 0);
        port_ = ntohs(addr.sin_port);

        thread_ = std::thread(&MockSoloistWsServer::run, this);
    }

    ~MockSoloistWsServer() {
        stop_.store(true);
        if (client_fd_ >= 0) {
            ::shutdown(client_fd_, SHUT_RDWR);
            ::close(client_fd_);
            client_fd_ = -1;
        }
        if (listen_fd_ >= 0) {
            ::shutdown(listen_fd_, SHUT_RDWR);
            ::close(listen_fd_);
            listen_fd_ = -1;
        }
        if (thread_.joinable()) thread_.join();
    }

    uint16_t port() const { return port_; }

    bool wait_for_messages(size_t count,
                           std::chrono::milliseconds timeout = std::chrono::seconds(2)) {
        std::unique_lock lock(mtx_);
        return cv_.wait_for(lock, timeout, [&] { return messages_.size() >= count; });
    }

    std::vector<nlohmann::json> messages() {
        std::lock_guard lock(mtx_);
        return messages_;
    }

    void push_text(const std::string& text) {
        std::lock_guard lock(send_mtx_);
        if (client_fd_ < 0) return;
        std::vector<uint8_t> frame;
        frame.push_back(0x81);
        if (text.size() < 126) {
            frame.push_back(static_cast<uint8_t>(text.size()));
        } else {
            frame.push_back(126);
            frame.push_back(static_cast<uint8_t>((text.size() >> 8) & 0xFF));
            frame.push_back(static_cast<uint8_t>(text.size() & 0xFF));
        }
        frame.insert(frame.end(), text.begin(), text.end());
        ::send(client_fd_, frame.data(), frame.size(), MSG_NOSIGNAL);
    }

private:
    bool read_exact(int fd, uint8_t* buf, size_t n) {
        size_t got = 0;
        while (got < n && !stop_.load()) {
            pollfd pfd{.fd = fd, .events = POLLIN, .revents = 0};
            const int r = ::poll(&pfd, 1, 50);
            if (r == 0) continue;
            if (r < 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) return false;
            const ssize_t k = ::recv(fd, buf + got, n - got, 0);
            if (k <= 0) return false;
            got += static_cast<size_t>(k);
        }
        return got == n;
    }

    void run() {
        while (!stop_.load()) {
            pollfd pfd{.fd = listen_fd_, .events = POLLIN, .revents = 0};
            if (::poll(&pfd, 1, 50) <= 0) continue;
            const int cfd = ::accept(listen_fd_, nullptr, nullptr);
            if (cfd < 0) break;
            {
                std::lock_guard lock(send_mtx_);
                client_fd_ = cfd;
            }

            std::string req;
            while (!stop_.load() && req.find("\r\n\r\n") == std::string::npos) {
                char c = 0;
                if (::recv(cfd, &c, 1, 0) != 1) break;
                req.push_back(c);
            }
            const std::string resp =
                "HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                "Sec-WebSocket-Accept: dummy\r\n\r\n";
            ::send(cfd, resp.data(), resp.size(), MSG_NOSIGNAL);

            while (!stop_.load()) {
                uint8_t hdr[2]{};
                if (!read_exact(cfd, hdr, 2)) break;
                const uint8_t opcode = hdr[0] & 0x0F;
                const bool masked = (hdr[1] & 0x80) != 0;
                size_t len = hdr[1] & 0x7F;
                if (len == 126) {
                    uint8_t ext[2]{};
                    if (!read_exact(cfd, ext, 2)) break;
                    len = (static_cast<size_t>(ext[0]) << 8) | ext[1];
                }
                uint8_t mask[4]{};
                if (masked && !read_exact(cfd, mask, 4)) break;
                std::string payload(len, '\0');
                if (len > 0 && !read_exact(cfd, reinterpret_cast<uint8_t*>(payload.data()), len)) {
                    break;
                }
                if (masked) {
                    for (size_t i = 0; i < len; ++i) {
                        payload[i] =
                            static_cast<char>(static_cast<uint8_t>(payload[i]) ^ mask[i & 3]);
                    }
                }
                if (opcode == 0x1) {
                    {
                        std::lock_guard lock(mtx_);
                        messages_.push_back(nlohmann::json::parse(payload));
                    }
                    cv_.notify_all();
                } else if (opcode == 0x8) {
                    break;
                }
            }
            break;
        }
    }

    int listen_fd_{-1};
    int client_fd_{-1};
    uint16_t port_{0};
    std::atomic<bool> stop_{false};
    std::thread thread_;
    std::mutex send_mtx_;
    std::mutex mtx_;
    std::condition_variable cv_;
    std::vector<nlohmann::json> messages_;
};

TEST(SoloistBackendTest, ParsesAndDiscoversEndpoints) {
    auto ep = SoloistConfig::parse_endpoint("ws://127.0.0.1:9090/");
    ASSERT_TRUE(ep.has_value());
    EXPECT_EQ(ep->first, "127.0.0.1");
    EXPECT_EQ(ep->second, 9090);

    const auto tmp = std::filesystem::temp_directory_path() / "sppoti_soloist_discover_test";
    std::filesystem::create_directories(tmp);
    {
        std::ofstream(tmp / "ws.addr") << "127.0.0.1\n";
        std::ofstream(tmp / "ws.port") << "9123\n";
    }
    auto disc = SoloistConfig::discover_endpoint(tmp);
    ASSERT_TRUE(disc.has_value());
    EXPECT_EQ(disc->first, "127.0.0.1");
    EXPECT_EQ(disc->second, 9123);
    std::filesystem::remove_all(tmp);
}

TEST(SoloistBackendTest, SendsExpectedTransportCommandsAndHandlesEvents) {
    MockSoloistWsServer server;
    SoloistPlaybackBackend backend(SoloistConfig{.host = "127.0.0.1", .port = server.port()});

    std::atomic<int> ended_count{0};
    std::mutex err_mtx;
    std::condition_variable err_cv;
    std::string last_error;

    backend.set_on_track_ended([&] { ended_count.fetch_add(1); });
    backend.set_on_error([&](const AppError& e) {
        {
            std::lock_guard lock(err_mtx);
            last_error = e.message;
        }
        err_cv.notify_all();
    });

    ASSERT_TRUE(backend.play("spotify:track:abc123", 15000));
    backend.pause();
    backend.resume();
    backend.seek_ms(30000);
    backend.set_volume(0.75f);
    backend.set_muted(true);
    backend.set_muted(false);

    ASSERT_TRUE(server.wait_for_messages(8));
    const auto msgs = server.messages();

    EXPECT_EQ(msgs[0]["command"], "play");
    EXPECT_EQ(msgs[0]["uri"], "spotify:track:abc123");
    EXPECT_EQ(msgs[1]["command"], "seek");
    EXPECT_EQ(msgs[1]["position_ms"], 15000);
    EXPECT_EQ(msgs[2]["command"], "pause");
    EXPECT_EQ(msgs[3]["command"], "play");
    EXPECT_EQ(msgs[4]["command"], "seek");
    EXPECT_EQ(msgs[4]["position_ms"], 30000);
    EXPECT_EQ(msgs[5]["command"], "set_volume");
    EXPECT_EQ(msgs[5]["volume"], 75);
    EXPECT_EQ(msgs[6]["command"], "set_volume");
    EXPECT_EQ(msgs[6]["volume"], 0);
    EXPECT_EQ(msgs[7]["command"], "set_volume");
    EXPECT_EQ(msgs[7]["volume"], 75);

    server.push_text(R"({"type":"playback_state","status":"playing"})");
    server.push_text(R"({"type":"playback_state","status":"stopped"})");
    server.push_text(R"({"type":"error","message":"Device not paired"})");

    {
        std::unique_lock lock(err_mtx);
        ASSERT_TRUE(
            err_cv.wait_for(lock, std::chrono::seconds(2), [&] { return !last_error.empty(); }));
    }
    EXPECT_EQ(last_error, "Device not paired");
    EXPECT_EQ(ended_count.load(), 1);
}

TEST(SoloistBackendTest, UnreachableServerReportsErrorWithoutCrash) {
    SoloistPlaybackBackend backend(SoloistConfig{.host = "127.0.0.1", .port = 1});
    std::string err_msg;
    backend.set_on_error([&](const AppError& e) { err_msg = e.message; });
    EXPECT_FALSE(backend.play("spotify:track:abc123", 0));
    EXPECT_FALSE(err_msg.empty());
}

TEST(SoloistBackendTest, StopWhenDisconnectedDoesNotReconnect) {
    SoloistPlaybackBackend backend(SoloistConfig{.host = "127.0.0.1", .port = 1});
    std::atomic<int> error_count{0};
    backend.set_on_error([&](const AppError&) { error_count.fetch_add(1); });
    backend.stop();
    EXPECT_EQ(error_count.load(), 0);
}

}  // namespace
}  // namespace sppoti::core
