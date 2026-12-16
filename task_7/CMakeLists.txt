cmake_minimum_required(VERSION 3.10)
project(fifo_server C)

set(CMAKE_C_STANDARD 11)
add_compile_options(-Wall -Wextra)
add_compile_definitions(_GNU_SOURCE)

find_package(Threads REQUIRED)

add_executable(server src/server.c src/thread_pool.c src/common.c)
add_executable(client src/client.c src/common.c)

target_link_libraries(server Threads::Threads)
target_link_libraries(client Threads::Threads)
