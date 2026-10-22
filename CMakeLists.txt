cmake_minimum_required(VERSION 3.13)
project(nova-shell)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

file(GLOB_RECURSE SOURCE_FILES src/*.cpp src/*.hpp)

# Primary shell executable
add_executable(nova ${SOURCE_FILES})
target_link_libraries(nova PRIVATE readline)

# Filter out main.cpp for the benchmark executable
list(FILTER SOURCE_FILES EXCLUDE REGEX ".*main\\.cpp$")

find_package(benchmark REQUIRED)
add_executable(nova_bench benchmark_nova.cpp ${SOURCE_FILES})
target_include_directories(nova_bench PRIVATE src)
target_link_libraries(nova_bench PRIVATE benchmark::benchmark readline pthread)
target_compile_options(nova_bench PRIVATE -O3 -march=native)