#include "core/audio/soloist_backend.hpp"

#include <arpa/inet.h>
#include <netdb.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <vector>

namespace sppoti::core {
namespace {

std::string trim_copy(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return std::string(s.substr(first, last - first + 1));
}

std::string base64_encode(const uint8_t* data, size_t len) {
    std::string out(((len + 2) / 3) * 4, '\0');
    const int n = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()), data,
                                  static_cast<int>(len));
    if (n < 0) return {};
    out.resize(static_cast<size_t>(n));
    return out;
}

bool write_all(int fd, const uint8_t* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        const ssize_t n = ::send(fd, data + sent, len - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

bool read_exact(int fd, uint8_t* buf, size_t len, const std::atomic<bool>& stop_flag) {
    size_t got = 0;
    while (got < len) {
        if (stop_flag.load(std::memory_order_acquire)) return false;
        pollfd pfd{.fd = fd, .events = POLLIN, .revents = 0};
        const int pr = ::poll(&pfd, 1, 100);
        if (pr < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (pr == 0) continue;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) return false;
        const ssize_t n = ::recv(fd, buf + got, len - got, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        got += static_cast<size_t>(n);
    }
    return true;
}

}  // namespace

std::optional<std::pair<std::string, uint16_t>> SoloistConfig::parse_endpoint(
    std::string_view spec) {
    std::string s = trim_copy(spec);
    if (s.rfind("ws://", 0) == 0) s.erase(0, 5);
    if (const auto slash = s.find('/'); slash != std::string::npos) s.resize(slash);
    const auto colon = s.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= s.size()) return std::nullopt;
    std::string host = s.substr(0, colon);
    if (host.size() >= 2 && host.front() == '[' && host.back() == ']') {
        host = host.substr(1, host.size() - 2);
    }
    try {
        const unsigned long p = std::stoul(s.substr(colon + 1));
        if (p == 0 || p > 65535) return std::nullopt;
        return std::make_pair(std::move(host), static_cast<uint16_t>(p));
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<std::pair<std::string, uint16_t>> SoloistConfig::discover_endpoint(
    const std::filesystem::path& data_dir) {
    std::filesystem::path dir = data_dir;
    if (dir.empty()) {
        if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
            dir = std::filesystem::path(xdg) / "soloist";
        } else if (const char* home = std::getenv("HOME"); home && *home) {
            dir = std::filesystem::path(home) / ".local" / "share" / "soloist";
        }
    }
    if (dir.empty()) return std::nullopt;

    std::ifstream port_f(dir / "ws.port");
    if (!port_f.is_open()) return std::nullopt;
    std::string port_str;
    std::getline(port_f, port_str);
    port_str = trim_copy(port_str);
    if (port_str.empty()) return std::nullopt;

    std::string host = "127.0.0.1";
    if (std::ifstream addr_f(dir / "ws.addr"); addr_f.is_open()) {
        std::string addr_str;
        std::getline(addr_f, addr_str);
        addr_str = trim_copy(addr_str);
        if (!addr_str.empty()) host = std::move(addr_str);
    }

    return parse_endpoint(host + ":" + port_str);
}

SoloistPlaybackBackend::SoloistPlaybackBackend(SoloistConfig config) : config_(std::move(config)) {}

SoloistPlaybackBackend::~SoloistPlaybackBackend() { disconnect(); }

void SoloistPlaybackBackend::emit_error(int32_t code, std::string msg, bool recoverable) {
    std::function<void(const AppError&)> cb;
    {
        std::lock_guard lock(cb_mutex_);
        cb = on_error_;
    }
    if (cb) {
        cb(AppError{.code = code, .message = std::move(msg), .recoverable = recoverable});
    }
}

void SoloistPlaybackBackend::disconnect() {
    stop_reader_.store(true, std::memory_order_release);
    int fd_to_close = -1;
    {
        std::lock_guard lock(io_mutex_);
        fd_to_close = sock_fd_;
        sock_fd_ = -1;
    }
    if (fd_to_close >= 0) {
        ::shutdown(fd_to_close, SHUT_RDWR);
        ::close(fd_to_close);
    }
    if (reader_thread_.joinable()) {
        if (reader_thread_.get_id() != std::this_thread::get_id()) {
            reader_thread_.join();
        } else {
            reader_thread_.detach();
        }
    }
}

bool SoloistPlaybackBackend::ensure_connected() {
    {
        std::lock_guard lock(io_mutex_);
        if (sock_fd_ >= 0) return true;
    }

    if (reader_thread_.joinable() && reader_thread_.get_id() != std::this_thread::get_id()) {
        stop_reader_.store(true, std::memory_order_release);
        reader_thread_.join();
    }

    std::string host = config_.host;
    uint16_t port = config_.port;
    if (host.empty() || port == 0) {
        if (auto discovered = SoloistConfig::discover_endpoint(config_.data_dir)) {
            host = discovered->first;
            port = discovered->second;
        } else {
            host = host.empty() ? "127.0.0.1" : host;
            port = (port == 0) ? 9090 : port;
        }
    }

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    const std::string port_s = std::to_string(port);
    if (::getaddrinfo(host.c_str(), port_s.c_str(), &hints, &res) != 0 || !res) {
        emit_error(-1, "Failed to resolve Spotify Soloist host: " + host);
        return false;
    }

    int fd = -1;
    for (addrinfo* p = res; p != nullptr; p = p->ai_next) {
        fd = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) continue;
        if (::connect(fd, p->ai_addr, p->ai_addrlen) == 0) break;
        ::close(fd);
        fd = -1;
    }
    ::freeaddrinfo(res);

    if (fd < 0) {
        emit_error(-1, "Cannot connect to Spotify Soloist at ws://" + host + ":" + port_s +
                           " (is soloist running with --ws?)");
        return false;
    }

    std::array<uint8_t, 16> nonce{};
    if (RAND_bytes(nonce.data(), static_cast<int>(nonce.size())) != 1) {
        ::close(fd);
        emit_error(-1, "Failed to generate WebSocket handshake key");
        return false;
    }
    const std::string ws_key = base64_encode(nonce.data(), nonce.size());
    const std::string req = "GET / HTTP/1.1\r\n"
                            "Host: " +
                            host + ":" + port_s +
                            "\r\n"
                            "Upgrade: websocket\r\n"
                            "Connection: Upgrade\r\n"
                            "Sec-WebSocket-Key: " +
                            ws_key +
                            "\r\n"
                            "Sec-WebSocket-Version: 13\r\n\r\n";

    if (!write_all(fd, reinterpret_cast<const uint8_t*>(req.data()), req.size())) {
        ::close(fd);
        emit_error(-1, "Failed to send WebSocket handshake to Spotify Soloist");
        return false;
    }

    std::string resp;
    resp.reserve(512);
    std::atomic<bool> no_stop{false};
    while (resp.find("\r\n\r\n") == std::string::npos && resp.size() < 4096) {
        uint8_t ch = 0;
        pollfd pfd{.fd = fd, .events = POLLIN, .revents = 0};
        const int pr = ::poll(&pfd, 1, 2000);
        if (pr <= 0 || ::recv(fd, &ch, 1, 0) != 1) {
            ::close(fd);
            emit_error(-1, "Timed out waiting for Spotify Soloist WebSocket handshake");
            return false;
        }
        resp.push_back(static_cast<char>(ch));
    }
    (void)no_stop;

    if (resp.find(" 101 ") == std::string::npos) {
        ::close(fd);
        emit_error(-1, "Spotify Soloist rejected WebSocket upgrade");
        return false;
    }

    {
        std::lock_guard lock(io_mutex_);
        sock_fd_ = fd;
    }
    stop_reader_.store(false, std::memory_order_release);
    reader_thread_ = std::thread(&SoloistPlaybackBackend::reader_loop, this);
    return true;
}

bool SoloistPlaybackBackend::send_raw_frame(uint8_t opcode, std::string_view payload) {
    std::array<uint8_t, 4> mask{};
    if (RAND_bytes(mask.data(), static_cast<int>(mask.size())) != 1) return false;

    std::vector<uint8_t> frame;
    frame.reserve(payload.size() + 14);
    frame.push_back(static_cast<uint8_t>(0x80 | (opcode & 0x0F)));

    const size_t len = payload.size();
    if (len < 126) {
        frame.push_back(static_cast<uint8_t>(0x80 | len));
    } else if (len <= 0xFFFF) {
        frame.push_back(static_cast<uint8_t>(0x80 | 126));
        frame.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
        frame.push_back(static_cast<uint8_t>(len & 0xFF));
    } else {
        frame.push_back(static_cast<uint8_t>(0x80 | 127));
        for (int shift = 56; shift >= 0; shift -= 8) {
            frame.push_back(static_cast<uint8_t>((static_cast<uint64_t>(len) >> shift) & 0xFF));
        }
    }

    frame.insert(frame.end(), mask.begin(), mask.end());
    for (size_t i = 0; i < len; ++i) {
        frame.push_back(static_cast<uint8_t>(static_cast<uint8_t>(payload[i]) ^ mask[i & 3]));
    }

    std::lock_guard lock(io_mutex_);
    if (sock_fd_ < 0) return false;
    if (!write_all(sock_fd_, frame.data(), frame.size())) {
        ::shutdown(sock_fd_, SHUT_RDWR);
        ::close(sock_fd_);
        sock_fd_ = -1;
        return false;
    }
    return true;
}

bool SoloistPlaybackBackend::send_text_frame(std::string_view payload) {
    if (!ensure_connected()) return false;
    if (send_raw_frame(0x1, payload)) return true;
    // Retry once on stale connection.
    if (!ensure_connected()) return false;
    return send_raw_frame(0x1, payload);
}

void SoloistPlaybackBackend::reader_loop() {
    while (!stop_reader_.load(std::memory_order_acquire)) {
        int fd = -1;
        {
            std::lock_guard lock(io_mutex_);
            fd = sock_fd_;
        }
        if (fd < 0) break;

        uint8_t hdr[2]{};
        if (!read_exact(fd, hdr, 2, stop_reader_)) break;

        const uint8_t opcode = hdr[0] & 0x0F;
        const bool masked = (hdr[1] & 0x80) != 0;
        uint64_t len = hdr[1] & 0x7F;
        if (len == 126) {
            uint8_t ext[2]{};
            if (!read_exact(fd, ext, 2, stop_reader_)) break;
            len = (static_cast<uint64_t>(ext[0]) << 8) | ext[1];
        } else if (len == 127) {
            uint8_t ext[8]{};
            if (!read_exact(fd, ext, 8, stop_reader_)) break;
            len = 0;
            for (uint8_t b : ext) len = (len << 8) | b;
        }
        if (len > 4 * 1024 * 1024) break;

        uint8_t mask_key[4]{};
        if (masked && !read_exact(fd, mask_key, 4, stop_reader_)) break;

        std::string payload(static_cast<size_t>(len), '\0');
        if (len > 0 && !read_exact(fd, reinterpret_cast<uint8_t*>(payload.data()),
                                   static_cast<size_t>(len), stop_reader_)) {
            break;
        }
        if (masked) {
            for (size_t i = 0; i < payload.size(); ++i) {
                payload[i] = static_cast<char>(static_cast<uint8_t>(payload[i]) ^ mask_key[i & 3]);
            }
        }

        if (opcode == 0x1) {
            handle_server_message(payload);
        } else if (opcode == 0x9) {
            send_raw_frame(0xA, payload);  // Pong
        } else if (opcode == 0x8) {
            break;
        }
    }

    std::lock_guard lock(io_mutex_);
    if (sock_fd_ >= 0) {
        ::close(sock_fd_);
        sock_fd_ = -1;
    }
}

void SoloistPlaybackBackend::handle_server_message(std::string_view json_text) {
    try {
        const auto j = nlohmann::json::parse(json_text);
        const std::string type = j.value("type", "");
        if (type == "error") {
            const std::string msg = j.value("message", "Spotify Soloist error");
            emit_error(-1, msg);
            return;
        }
        if (type == "playback_state") {
            const std::string status = j.value("status", "");
            bool trigger_ended = false;
            {
                std::lock_guard lock(state_mutex_);
                if (status == "playing") {
                    was_playing_ = true;
                } else if (status == "stopped" && was_playing_) {
                    was_playing_ = false;
                    trigger_ended = true;
                }
            }
            if (trigger_ended) {
                std::function<void()> cb;
                {
                    std::lock_guard lock(cb_mutex_);
                    cb = on_track_ended_;
                }
                if (cb) cb();
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "[soloist] Failed to parse server event: " << e.what() << '\n';
    }
}

bool SoloistPlaybackBackend::play(std::string_view uri, uint32_t start_pos_ms) {
    if (uri.empty()) return false;
    {
        std::lock_guard lock(state_mutex_);
        active_uri_ = std::string(uri);
        was_playing_ = false;
    }
    nlohmann::json cmd{{"type", "command"}, {"command", "play"}, {"uri", std::string(uri)}};
    if (!send_text_frame(cmd.dump())) return false;
    if (start_pos_ms > 0) {
        seek_ms(start_pos_ms);
    }
    return true;
}

void SoloistPlaybackBackend::pause() {
    nlohmann::json cmd{{"type", "command"}, {"command", "pause"}};
    send_text_frame(cmd.dump());
}

void SoloistPlaybackBackend::resume() {
    nlohmann::json cmd{{"type", "command"}, {"command", "play"}};
    send_text_frame(cmd.dump());
}

void SoloistPlaybackBackend::stop() {
    {
        std::lock_guard lock(state_mutex_);
        was_playing_ = false;
        active_uri_.clear();
    }
    nlohmann::json cmd{{"type", "command"}, {"command", "pause"}};
    send_text_frame(cmd.dump());
}

void SoloistPlaybackBackend::seek_ms(uint32_t pos_ms) {
    nlohmann::json cmd{{"type", "command"}, {"command", "seek"}, {"position_ms", pos_ms}};
    send_text_frame(cmd.dump());
}

void SoloistPlaybackBackend::set_volume(float linear_0_to_1) {
    const float clamped = std::clamp(linear_0_to_1, 0.0f, 1.0f);
    volume_.store(clamped, std::memory_order_release);
    const int pct = muted_.load(std::memory_order_acquire)
                        ? 0
                        : static_cast<int>(std::lround(clamped * 100.0f));
    nlohmann::json cmd{{"type", "command"}, {"command", "volume"}, {"volume", pct}};
    send_text_frame(cmd.dump());
}

void SoloistPlaybackBackend::set_muted(bool muted) {
    muted_.store(muted, std::memory_order_release);
    const int pct = muted ? 0 : static_cast<int>(std::lround(volume_.load() * 100.0f));
    nlohmann::json cmd{{"type", "command"}, {"command", "volume"}, {"volume", pct}};
    send_text_frame(cmd.dump());
}

void SoloistPlaybackBackend::set_on_track_ended(std::function<void()> cb) {
    std::lock_guard lock(cb_mutex_);
    on_track_ended_ = std::move(cb);
}

void SoloistPlaybackBackend::set_on_error(std::function<void(const AppError&)> cb) {
    std::lock_guard lock(cb_mutex_);
    on_error_ = std::move(cb);
}

}  // namespace sppoti::core
