cmake_minimum_required(VERSION 3.16)

project(server LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Threads REQUIRED)

add_executable(server
    src/main.c
    src/server/server.c
    src/server/fifo.c
    src/server/transfer.c
)
target_include_directories(server PRIVATE include)
target_link_libraries(server PRIVATE Threads::Threads)

add_executable(client
    src/client/main.c
    src/client/client.c
)
target_include_directories(client PRIVATE include)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(server PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(client PRIVATE -Wall -Wextra -Wpedantic)
endif()
