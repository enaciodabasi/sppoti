#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <span>
#include <vector>

namespace sppoti::core {

template <typename T>
class RingBuffer {
public:
    explicit RingBuffer(size_t min_cap)
        : cap_(std::bit_ceil(std::max<size_t>(1, min_cap))), mask_(cap_ - 1), buf_(cap_) {}
    size_t push(std::span<const T> src) {
        const size_t w = w_.load(std::memory_order_relaxed);
        const size_t n = std::min(src.size(), cap_ - (w - r_.load(std::memory_order_acquire)));
        const size_t pos = w & mask_, first = std::min(n, cap_ - pos);
        std::copy_n(src.data(), first, buf_.data() + pos);
        if (n > first) std::copy_n(src.data() + first, n - first, buf_.data());
        w_.store(w + n, std::memory_order_release);
        return n;
    }
    size_t pop(std::span<T> dst) {
        const size_t r = r_.load(std::memory_order_relaxed);
        const size_t n = std::min(dst.size(), w_.load(std::memory_order_acquire) - r);
        const size_t pos = r & mask_, first = std::min(n, cap_ - pos);
        std::copy_n(buf_.data() + pos, first, dst.data());
        if (n > first) std::copy_n(buf_.data(), n - first, dst.data() + first);
        r_.store(r + n, std::memory_order_release);
        return n;
    }
    size_t write_index() const { return w_.load(std::memory_order_acquire); }
    void discard_up_to(size_t target_w) {
        const size_t r = r_.load(std::memory_order_relaxed);
        const size_t w = w_.load(std::memory_order_acquire);
        if (target_w - r <= w - r) r_.store(target_w, std::memory_order_release);
    }
    void clear() { r_.store(w_.load(std::memory_order_acquire), std::memory_order_release); }
    size_t readable() const {
        return w_.load(std::memory_order_acquire) - r_.load(std::memory_order_acquire);
    }
    size_t writable() const { return cap_ - readable(); }
    size_t capacity() const { return cap_; }

private:
    const size_t cap_, mask_;
    std::vector<T> buf_;
    alignas(64) std::atomic<size_t> w_{0};
    alignas(64) std::atomic<size_t> r_{0};
};

}  // namespace sppoti::core
