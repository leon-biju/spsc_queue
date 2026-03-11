#ifndef SPSC_QUEUE_SPSC_QUEUE_H
#define SPSC_QUEUE_SPSC_QUEUE_H

#include <array>
#include <atomic>


template<typename T, size_t Capacity>
class SPSCQueue {
    static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");
    static constexpr size_t MASK = Capacity - 1;

    //TODO: keep locally cached head for push (producer) and only read the actual value if this local one suggests full

    std::array<T, Capacity> data_;

    // these are monotonically increasing and btw, these WILL overflow, but this is valid and expected
    alignas(64) std::atomic<size_t> head_ {0}; //only modified by consumer
    alignas(64) std::atomic<size_t> tail_ {0}; //only modified by producer

public:
    SPSCQueue() = default;

    SPSCQueue(const SPSCQueue&) = delete;
    SPSCQueue& operator=(const SPSCQueue&) = delete;
    SPSCQueue(SPSCQueue&&) = delete;
    SPSCQueue& operator=(SPSCQueue&&) = delete;

    ~SPSCQueue() = default;

    void push(const T val) {
        const auto tail = tail_.load(std::memory_order_relaxed);

        while (head_.load(std::memory_order_acquire) + Capacity - tail == 0) { //NOLINT
            /* queue is full so busy wait */
        }

        data_[tail & MASK] = std::move(val);
        tail_.store(tail + 1, std::memory_order_release);
    }

    T pop() {
        const auto head = head_.load(std::memory_order_relaxed);

        while (tail_.load(std::memory_order_acquire) == head) { //NOLINT
            /* queue is empty so busy wait */
        } //TODO: keep cached values so we don't have to go onto different cache lines

        T val = std::move(data_[head & MASK]);
        head_.store(head + 1, std::memory_order_release);
        return val;
    }

    [[nodiscard]] bool empty() const {
        const auto head { head_.load(std::memory_order_relaxed)};
        const auto tail { tail_.load(std::memory_order_relaxed)};

        if (head == tail) {
            return true;
        }
        return false;
    }

    [[nodiscard]] bool full() const {
        const auto head { head_.load(std::memory_order_relaxed) };
        const auto tail { tail_.load(std::memory_order_relaxed) };

        if (head + Capacity - tail == 0) {
            return true;
        }
        return false;
    }

};

#endif //SPSC_QUEUE_SPSC_QUEUE_H