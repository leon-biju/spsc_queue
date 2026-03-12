#ifndef SPSC_QUEUE_SPSC_QUEUE_H
#define SPSC_QUEUE_SPSC_QUEUE_H

#include <array>
#include <atomic>

// The tails and heads are monotonically increasing
// They WILL overflow, but this is valid and expected

// The cache values may be non-atomic since only one thread can access them

struct alignas(std::hardware_destructive_interference_size) ProducerData {
    std::atomic<size_t> tail {0};
    size_t head_cache {0};
};

struct alignas(std::hardware_destructive_interference_size) ConsumerData {
    std::atomic<size_t> head {0};
    size_t tail_cache {0};
};

template<typename T, size_t Capacity>
class SPSCQueue {
    static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");
    static constexpr size_t MASK = Capacity - 1;


    std::array<T, Capacity> data_;
    ProducerData producer_;
    ConsumerData consumer_;

public:
    SPSCQueue() = default;

    SPSCQueue(const SPSCQueue&) = delete;
    SPSCQueue& operator=(const SPSCQueue&) = delete;
    SPSCQueue(SPSCQueue&&) = delete;
    SPSCQueue& operator=(SPSCQueue&&) = delete;

    ~SPSCQueue() = default;

    void push(const T val) {
        const auto tail = producer_.tail.load(std::memory_order_relaxed);

        if (tail - producer_.head_cache == Capacity) {
            while (tail - producer_.head_cache == Capacity) {
                //if consumer and producer are pinned to two diff cores consider yielding the thread
                /* busy wait */
                producer_.head_cache = consumer_.head.load(std::memory_order_acquire);
            }
        }


        data_[tail & MASK] = std::move(val);
        producer_.tail.store(tail + 1, std::memory_order_release);
    }

    T pop() {
        const auto head = consumer_.head.load(std::memory_order_relaxed);

        if (head == consumer_.tail_cache) {
            while (head == consumer_.tail_cache) {
                //if consumer and producer are pinned to two diff cores consider yielding the thread
                /* busy wait */
                consumer_.tail_cache = producer_.tail.load(std::memory_order_acquire);
            }
        }


        T val = std::move(data_[head & MASK]);
        consumer_.head.store(head + 1, std::memory_order_release);
        return val;
    }

    [[nodiscard]] bool empty() const {
        const auto head { consumer_.head.load(std::memory_order_relaxed)};
        const auto tail { producer_.tail.load(std::memory_order_relaxed)};

        if (head == tail) {
            return true;
        }
        return false;
    }

    [[nodiscard]] bool full() const {
        const auto head { consumer_.head.load(std::memory_order_relaxed)};
        const auto tail { producer_.tail.load(std::memory_order_relaxed)};

        if (head + Capacity - tail == 0) {
            return true;
        }
        return false;
    }

};

#endif //SPSC_QUEUE_SPSC_QUEUE_H