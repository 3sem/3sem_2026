cmake_minimum_required(VERSION 3.10)
project(IPC_Benchmark C)

set(CMAKE_C_STANDARD 11)

add_executable(ipc_bench main.c ipc_bench.c)

target_compile_definitions(ipc_bench PRIVATE 
    _GNU_SOURCE 
    _POSIX_C_SOURCE=199309L
)

target_compile_options(ipc_bench PRIVATE -O3 -Wall -Wextra)

add_custom_target(run_tests
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/benchmark.py
    DEPENDS ipc_bench
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    COMMENT "Запуск бенчмарков IPC и генерация графиков..."
)