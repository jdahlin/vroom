# fastbase64's Makefile: the unit test, run by ctest, and the benchmark, built only
cmake_minimum_required(VERSION 3.20)
project(fastbase64 C)
set(CMAKE_C_STANDARD 99)

add_library(fastbase64 STATIC src/chromiumbase64.c src/quicktimebase64.c src/scalarbase64.c)
target_include_directories(fastbase64 PUBLIC include)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    target_sources(fastbase64 PRIVATE src/klompavxbase64.c src/fastavxbase64.c)
    target_compile_options(fastbase64 PUBLIC -mavx2)
    target_compile_definitions(fastbase64 PUBLIC HAVE_AVX2)
    # (it reads the cycle counter with rdtsc)
    add_executable(basic_benchmark benchmarks/basic_benchmark.c)
    target_link_libraries(basic_benchmark PRIVATE fastbase64)
endif()

add_executable(unit tests/unit.c)
target_link_libraries(unit PRIVATE fastbase64)

enable_testing()
add_test(NAME unit COMMAND unit)
