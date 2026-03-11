#include <benchmark/benchmark.h>

#include <atomic>
#include <numeric>
#include <thread>
#include <print>

#include "spsc_queue.h"


// Pins thread to a logical core if possible (Linux).
// Caller passes 0 for producer, 1 for consumer
static void pin_thread(const int core) {
#ifdef __linux__
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core, &cpuset);
    pthread_setaffinity_np(pthread_self(), sizeof(cpuset), &cpuset);
#else
    (void)core;
#endif
}

// THROUGHPUT

// Single-threaded push+pop back-to-back (upper-bound throughput, no contention).
// Measures raw round-trip cost when the queue never crosses a thread boundary.
template <std::size_t Cap>
static void BM_Throughput_SingleThread(benchmark::State& state) {
    SPSCQueue<int, Cap> q;
    int val = 0;
    for (auto _ : state) {
        q.push(1);
        benchmark::DoNotOptimize(q.pop());
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK_TEMPLATE(BM_Throughput_SingleThread, 64);
BENCHMARK_TEMPLATE(BM_Throughput_SingleThread, 1024);
BENCHMARK_TEMPLATE(BM_Throughput_SingleThread, 65536);

// Two-thread throughput: producer and consumer run concurrently
// realistic case, measures sustained msg/s across core boundary
template <std::size_t Cap>
static void BM_Throughput_TwoThread(benchmark::State& state) {
    SPSCQueue<int, Cap> q;
    std::atomic<bool> running {true};

    auto producer = std::thread([&] {
        pin_thread(0);
        while (running.load(std::memory_order_relaxed))
            q.push(1);
    });
    pin_thread(1);
    int64_t ops = 0;
    for (auto _: state) {
        benchmark::DoNotOptimize(q.pop());
        ++ops;
    }
    running.store(false, std::memory_order_relaxed);
    q.pop(); //unblock producer since it's waiting on full queue
    producer.join();

    state.SetItemsProcessed(ops);

}

BENCHMARK_TEMPLATE(BM_Throughput_TwoThread, 64);
BENCHMARK_TEMPLATE(BM_Throughput_TwoThread, 1024);
BENCHMARK_TEMPLATE(BM_Throughput_TwoThread, 65536);

// Latency (round-trip)

// Ping-pong between two threads: producer sends a token, consumer echoes it
// back on a second queue. Measures full round-trip latency (half = one-way).
static void BM_Latency_PingPong(benchmark::State& state) {

    SPSCQueue<int, 2> ping; // producer -> consumer
    SPSCQueue<int, 2> pong; // consumer -> producer

    std::atomic<bool> running{true};

    auto consumer = std::thread([&] {
        pin_thread(1);
        while (running.load(std::memory_order_relaxed))
            pong.push(ping.pop());
    });

    pin_thread(0);
    for (auto _ : state) {
        const auto start = std::chrono::high_resolution_clock::now();
        ping.push(1);
        pong.pop();
        const auto end = std::chrono::high_resolution_clock::now();
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        state.SetIterationTime(ns * 1e-9);
    }

    running.store(false, std::memory_order_relaxed);
    // Unblock the consumer if it's waiting on an empty ping queue.
    ping.push(0);
    consumer.join();
}
BENCHMARK(BM_Latency_PingPong)->UseManualTime()->Unit(benchmark::kNanosecond);





// Vary payload size to see where copy cost starts to dominate queue overhead.
template <std::size_t PayloadBytes>
struct Payload {
    alignas(64) std::array<std::byte, PayloadBytes> data{};
};

template <std::size_t PayloadBytes, std::size_t Cap = 1024>
static void BM_Throughput_PayloadSize(benchmark::State& state) {
    SPSCQueue<Payload<PayloadBytes>, Cap> q;
    std::atomic<bool> running{true};

    auto producer = std::thread([&] {
        pin_thread(0);
        while (running.load(std::memory_order_relaxed))
            q.push({});
    });

    pin_thread(1);
    int64_t ops = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(q.pop());
        ++ops;
    }

    running.store(false, std::memory_order_relaxed);
    q.pop(); // unblock producer
    producer.join();

    state.SetBytesProcessed(ops * PayloadBytes);
    state.SetItemsProcessed(ops);
}
BENCHMARK_TEMPLATE(BM_Throughput_PayloadSize, 8);
BENCHMARK_TEMPLATE(BM_Throughput_PayloadSize, 64);
BENCHMARK_TEMPLATE(BM_Throughput_PayloadSize, 256);
BENCHMARK_TEMPLATE(BM_Throughput_PayloadSize, 1024);



// Producer pushes a full burst of N items then stops; consumer drains it
// Measures drain rate when the queue starts full, no waiting on producer
template <std::size_t Cap>
static void BM_BurstDrain(benchmark::State& state) {
    SPSCQueue<int, Cap> q;
    const int burst = static_cast<int>(Cap);

    for (auto _ : state) {
        state.PauseTiming();
        // Fill the queue off the clock.
        for (int i = 0; i < burst; ++i) q.push(i);
        state.ResumeTiming();

        for (int i = 0; i < burst; ++i)
            benchmark::DoNotOptimize(q.pop());
    }

    state.SetItemsProcessed(state.iterations() * burst);
}
BENCHMARK_TEMPLATE(BM_BurstDrain, 64);
BENCHMARK_TEMPLATE(BM_BurstDrain, 1024);
BENCHMARK_TEMPLATE(BM_BurstDrain, 65536);

// Contended vs uncontended

// Producer runs as fast as possible; measure consumer throughput when the
// queue is almost always full (contended) vs with an artificially slowed
// producer (uncontended consumer side).
static void BM_Contended_Consumer(benchmark::State& state) {
    SPSCQueue<int, 1024> q;
    std::atomic<bool> running{true};

    auto producer = std::thread([&] {
        pin_thread(0);
        while (running.load(std::memory_order_relaxed))
            q.push(1); // flat-out
    });

    pin_thread(1);
    int64_t ops = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(q.pop());
        ++ops;
    }
    running.store(false, std::memory_order_relaxed);
    q.pop();
    producer.join();
    state.SetItemsProcessed(ops);
}
BENCHMARK(BM_Contended_Consumer);

static void BM_Uncontended_Consumer(benchmark::State& state) {
    // Producer pauses briefly after each push so the consumer is rarely blocked.
    SPSCQueue<int, 1024> q;
    std::atomic<bool> running{true};

    auto producer = std::thread([&] {
        pin_thread(0);
        while (running.load(std::memory_order_relaxed)) {
            q.push(1);
            // Yield to simulate a producer doing some work between pushes.
            std::this_thread::yield();
        }
    });

    pin_thread(1);
    int64_t ops = 0;
    for (auto _ : state) {
        benchmark::DoNotOptimize(q.pop());
        ++ops;
    }
    running.store(false, std::memory_order_relaxed);
    if (q.full()) { //unblock the producer
        q.pop();
    }
    producer.join();
    state.SetItemsProcessed(ops);
}
BENCHMARK(BM_Uncontended_Consumer);

BENCHMARK_MAIN();