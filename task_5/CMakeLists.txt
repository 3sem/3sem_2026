cmake_minimum_required(VERSION 3.10)
project(signal_chat C)

set(CMAKE_C_STANDARD 11)
add_compile_options(-Wall -Wextra)
add_compile_definitions(_GNU_SOURCE)

add_executable(chat src/main.c src/transport.c)
