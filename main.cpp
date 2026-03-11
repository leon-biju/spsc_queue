#include <print>
#include <thread>

#include "spsc_queue.h"

int main2() {
    auto queue = SPSCQueue<int, 2>();

    queue.push(1);
    queue.push(2);

    std::println("{}", queue.pop());
    std::println("{}", queue.pop());
    return 0;
}

int main() {
    auto queue = SPSCQueue<u_int32_t, 1024>();
    //std::println("Hello World");

    auto producer = std::thread([&]() {
        for (u_int32_t i = 0; i <= 100'000'000; ++i) {
            queue.push(i);
            //std::println("Pushed = {}", i);
        }
        //std::println("Producer done!");
    });

    auto consumer = std::thread([&]() {
        for (u_int32_t i = 0; i <= 100'000'000; ++i) {
            queue.pop();
            //std::println("Pop = {}", queue.pop());
        }
        //std::println("Consumer done!");
    });


    producer.join();
    consumer.join();
    return 0;
}