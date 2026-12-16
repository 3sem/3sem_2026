cmake_minimum_required(VERSION 3.16)

project(monte_carlo_sc LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(monte_carlo STATIC src/monte_carlo.c)
target_include_directories(monte_carlo PUBLIC include)

add_library(discovery STATIC src/discovery.c)
target_link_libraries(discovery PUBLIC monte_carlo)

add_executable(mc_server src/server.c)
target_link_libraries(mc_server PRIVATE discovery)

add_executable(mc_client src/client.c)
target_link_libraries(mc_client PRIVATE discovery)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    foreach(target IN ITEMS monte_carlo discovery mc_server mc_client)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endforeach()
endif()
