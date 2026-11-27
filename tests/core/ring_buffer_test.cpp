#include "core/audio/ring_buffer.hpp"

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstddef>
#include <numeric>
#include <span>
#include <thread>
#include <vector>

namespace sppoti::core {
namespace {

TEST(RingBufferTest, AC3_PowerOfTwoCapacityBoundariesAndClear) {
    RingBuffer<float> rb(5);
    EXPECT_GE(rb.capacity(), 5u);
    EXPECT_TRUE(std::has_single_bit(rb.capacity()));
    EXPECT_EQ(rb.readable(), 0u);
    EXPECT_EQ(rb.writable(), rb.capacity());

    std::array<float, 4> empty_out{};
    EXPECT_EQ(rb.pop(empty_out), 0u);
    std::vector<float> full_in(rb.capacity());
    std::iota(full_in.begin(), full_in.end(), 1.0f);
    EXPECT_EQ(rb.push(full_in), rb.capacity());
    EXPECT_EQ(rb.writable(), 0u);
    EXPECT_EQ(rb.push(std::array<float, 2>{99.0f, 100.0f}), 0u);

    rb.clear();
    EXPECT_EQ(rb.readable(), 0u);
    EXPECT_EQ(rb.writable(), rb.capacity());
    EXPECT_EQ(rb.pop(empty_out), 0u);
}

TEST(RingBufferTest, AC3_WraparoundPreservesSampleOrder) {
    RingBuffer<float> rb(8);
    ASSERT_EQ(rb.capacity(), 8u);
    EXPECT_EQ(rb.push(std::array<float, 6>{1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f}), 6u);

    std::array<float, 4> out1{};
    EXPECT_EQ(rb.pop(out1), 4u);
    EXPECT_EQ(out1, (std::array<float, 4>{1.0f, 2.0f, 3.0f, 4.0f}));

    // Remaining: [5, 6]. Push 6 more to wrap across capacity=8 boundary.
    EXPECT_EQ(rb.push(std::array<float, 6>{7.0f, 8.0f, 9.0f, 10.0f, 11.0f, 12.0f}), 6u);
    std::array<float, 8> out2{};
    EXPECT_EQ(rb.pop(out2), 8u);
    EXPECT_EQ(out2, (std::array<float, 8>{5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f, 11.0f, 12.0f}));
}

TEST(RingBufferTest, AC3_ConcurrentSpscStress) {
    constexpr size_t kTotal = 200'000;
    RingBuffer<float> rb(256);
    std::vector<float> consumed(kTotal, -1.0f);

    std::thread producer([&] {
        std::array<float, 37> chunk{};
        for (size_t sent = 0; sent < kTotal;) {
            const size_t n = std::min(chunk.size(), kTotal - sent);
            for (size_t i = 0; i < n; ++i) chunk[i] = static_cast<float>(sent + i);
            const size_t pushed = rb.push(std::span<const float>{chunk.data(), n});
            sent += pushed;
            if (pushed == 0) std::this_thread::yield();
        }
    });
    std::thread consumer([&] {
        for (size_t recvd = 0; recvd < kTotal;) {
            const size_t n = std::min<size_t>(29, kTotal - recvd);
            const size_t popped = rb.pop(std::span<float>{consumed.data() + recvd, n});
            recvd += popped;
            if (popped == 0) std::this_thread::yield();
        }
    });
    producer.join();
    consumer.join();

    EXPECT_EQ(rb.readable(), 0u);
    for (size_t i = 0; i < kTotal; ++i) {
        ASSERT_FLOAT_EQ(consumed[i], static_cast<float>(i)) << "index " << i;
    }
}

}  // namespace
}  // namespace sppoti::core
