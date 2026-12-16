cmake_minimum_required(VERSION 3.10)
project(fsmon C)

set(CMAKE_C_STANDARD 11)
add_compile_options(-Wall -Wextra)
add_compile_definitions(_GNU_SOURCE)

add_executable(fsmon src/main.c src/monitor.c src/backup.c src/util.c)
