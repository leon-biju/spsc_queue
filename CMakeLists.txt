cmake_minimum_required(VERSION 4.1)
project(spsc_queue)

set(CMAKE_CXX_STANDARD 23)

add_compile_options(
        -Wall
        -Wextra
        -Wpedantic
        $<$<CONFIG:Release>:-O2>
        $<$<CONFIG:Release>:-march=native>
        $<$<CONFIG:Debug>:-O0>
        $<$<CONFIG:Debug>:-g>
)

if(SANITIZE)
    add_compile_options(-fsanitize=${SANITIZE} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${SANITIZE})
endif()


include(FetchContent)
FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip
)
FetchContent_Declare(
        googlebenchmark
        URL https://github.com/google/benchmark/archive/refs/tags/v1.9.1.zip
)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)


FetchContent_MakeAvailable(googletest googlebenchmark)
enable_testing()

add_library( spsc_queue_lib INTERFACE )
target_include_directories(spsc_queue_lib
        INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

#Main executable
add_executable(spsc_queue main.cpp)
target_link_libraries(spsc_queue spsc_queue_lib)

#Testing executable
add_executable(spsc_queue_tests tests/spsc_queue_tests.cpp)
target_link_libraries(spsc_queue_tests
        spsc_queue_lib
        GTest::gtest_main
)

#Benchmark executable
add_executable(spsc_queue_benchmarks benchmarks/bench_spsc_queue.cpp)
target_link_libraries(spsc_queue_benchmarks
        spsc_queue_lib
        benchmark::benchmark
)

include(GoogleTest)
gtest_discover_tests(spsc_queue_tests)
