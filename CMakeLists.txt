cmake_minimum_required(VERSION 3.13)

project(nova-shell)

file(GLOB_RECURSE SOURCE_FILES src/*.cpp src/*.hpp)

set(CMAKE_CXX_STANDARD 23)

add_executable(nova ${SOURCE_FILES})

target_link_libraries(nova PRIVATE readline)