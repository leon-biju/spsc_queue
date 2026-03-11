#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

#include "spsc_queue.h"


using namespace std::chrono_literals;

// HELPER FUNCTIONS

template <typename F>
std::thread spawn(F&& f) {
    return std::thread(std::forward<F>(f));
}

// Push N items from a background thread, join, then drain and return the values
// in the order they were popped.
template <std::size_t Cap>
std::vector<int> produce_then_consume(const std::vector<int>& items) {
    SPSCQueue<int, Cap> q;
    std::thread t = spawn([&] {
        for (int v : items) q.push(v);
    });
    std::vector<int> out;
    out.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        out.push_back(q.pop());
    }
    t.join();
    return out;
}

// Basic correctness
TEST(SPSCQueue, SinglePushPop) {
    SPSCQueue<int, 8> q;
    auto t = spawn([&]{ q.push(42); });
    EXPECT_EQ(q.pop(), 42);
    t.join();
}

TEST(SPSCQueue, FIFOOrdering) {
    // items must come out in insertion order.
    constexpr int N = 64;
    std::vector<int> src(N);
    std::iota(src.begin(), src.end(), 0);

    const auto out = produce_then_consume<64>(src);

    ASSERT_EQ(out.size(), src.size());
    EXPECT_EQ(out, src);
}

TEST(SPSCQueue, FIFOOrderingAcrossWrapAround) {
    // Use small queue so head and tail wrap around many times.
    constexpr std::size_t Cap = 4;
    constexpr int N = 64;   // force wraparounds
    SPSCQueue<int, Cap> q;

    std::vector<int> received;
    received.reserve(N);

    std::thread producer = spawn([&]{
        for (int i = 0; i < N; ++i) {
            q.push(i);
        }
    });

    for (int i = 0; i < N; ++i) {
        received.push_back(q.pop());
    }

    producer.join();

    ASSERT_EQ(static_cast<int>(received.size()), N);
    for (int i = 0; i < N; ++i) {
        EXPECT_EQ(received[i], i) << "mismatch at position " << i;
    }
}

// Capacity / back-pressure

TEST(SPSCQueue, ProducerBlocksUntilConsumerMakesRoom) {
    // Queue of size 1. Producer pushes two items; second push must block
    // until consumer has taken the first.
    SPSCQueue<int, 1> q;

    std::atomic<bool> second_push_started{false};

    std::thread producer = spawn([&]{
        q.push(1);
        second_push_started.store(true, std::memory_order_release);
        q.push(2);   // must busy-wait here
    });

    // Wait until producer has at least queued the first item.
    while (!second_push_started.load(std::memory_order_acquire))
        std::this_thread::yield();

    // Give the producer a moment to reach the second push (and block).
    std::this_thread::sleep_for(1ms);

    EXPECT_EQ(q.pop(), 1);
    EXPECT_EQ(q.pop(), 2);

    producer.join();
}

TEST(SPSCQueue, ConsumerBlocksUntilProducerPushes) {
    SPSCQueue<int, 8> q;
    std::atomic<bool> pop_returned{false};

    std::thread consumer = spawn([&]{
        q.pop();
        pop_returned.store(true, std::memory_order_release);
    });

    // Consumer should be blocked. Wait a bit to confirm.
    std::this_thread::sleep_for(2ms);
    EXPECT_FALSE(pop_returned.load(std::memory_order_acquire));

    q.push(99);
    consumer.join();
    EXPECT_TRUE(pop_returned.load(std::memory_order_acquire));
}

// Data integrity

TEST(SPSCQueue, LargeVolumeSumCheck) {
    // Verify no values are dropped, duplicated, or corrupted.
    constexpr int N = 100'000;
    SPSCQueue<int, 1024> q;

    constexpr u_int64_t expected_sum = static_cast<u_int64_t>(N) * (N - 1) / 2;

    std::atomic<u_int64_t> actual_sum{0};
    std::thread producer = spawn([&]{
        for (int i = 0; i < N; ++i) {
            q.push(i);
        }
    });

    std::thread consumer = spawn([&] {
        u_int64_t s = 0;
        for (int i = 0; i < N; ++i) {
            s += q.pop();
        }
        actual_sum.store(s, std::memory_order_release);
    });

    producer.join();
    consumer.join();

    EXPECT_EQ(actual_sum.load(), expected_sum);
}

TEST(SPSCQueue, CorrectCountOfItems) {
    constexpr int N = 10'000;
    SPSCQueue<int, 256> q;
    std::atomic<int> count{0};

    auto producer = spawn([&]{
        for (int i = 0; i < N; ++i) {
            q.push(i);
        }
    });

    auto consumer = spawn([&]{
        for (int i = 0; i < N; ++i) {
            q.pop(); count.fetch_add(1);
        }
    });

    producer.join();
    consumer.join();

    EXPECT_EQ(count.load(), N);
}

// Non-trivial types

TEST(SPSCQueue, StringPayload) {
    SPSCQueue<std::string, 8> q;

    const std::vector<std::string> src = {"hello", "world", "hello", "asu frat leader"};
    std::thread producer = spawn([&]{
        for (auto& s : src) {
            q.push(s);
        }
    });

    for (const auto& expected : src)
        EXPECT_EQ(q.pop(), expected);

    producer.join();
}

struct Point { int x, y; };

TEST(SPSCQueue, StructPayload) {
    SPSCQueue<Point, 8> q;

    auto producer = spawn([&]{
        q.push({1, 2});
        q.push({3, 4});
    });

    const auto p1 = q.pop();
    const auto p2 = q.pop();
    producer.join();

    EXPECT_EQ(p1.x, 1); EXPECT_EQ(p1.y, 2);
    EXPECT_EQ(p2.x, 3); EXPECT_EQ(p2.y, 4);
}

// Reuse after full drain

TEST(SPSCQueue, QueueIsReusableAfterDrain) {
    // A queue that is filled, drained, then filled again must still be correct.
    // This exercises index wrap-around at the boundary.
    SPSCQueue<int, 4> q;

    for (int round = 0; round < 3; ++round) {
        auto producer = spawn([&]{
            for (int i = 0; i < 4; ++i) q.push(i + round * 10);
        });
        for (int i = 0; i < 4; ++i)
            EXPECT_EQ(q.pop(), i + round * 10) << "round=" << round;
        producer.join();
    }
}