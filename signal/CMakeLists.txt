cmake_minimum_required(VERSION 3.16)

project(signal_transfer LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(signal_transfer_options INTERFACE)
target_compile_definitions(signal_transfer_options INTERFACE _POSIX_C_SOURCE=200809L)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(signal_transfer_options INTERFACE -Wall -Wextra -Wpedantic)
endif()

add_library(signal_transfer STATIC
    src/send_file.c
    src/receive_file.c
    src/signal_channel.c
)
target_include_directories(signal_transfer PUBLIC include)
target_link_libraries(signal_transfer PUBLIC signal_transfer_options)

add_executable(sender src/sender.c)
target_link_libraries(sender PRIVATE signal_transfer)

add_executable(receiver src/receiver.c)
target_link_libraries(receiver PRIVATE signal_transfer)

include(CTest)
if(BUILD_TESTING)
    enable_language(CXX)
    find_package(GTest CONFIG REQUIRED)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    include(GoogleTest)

    add_executable(signal_channel_test tests/signal_channel_test.cpp)
    target_compile_features(signal_channel_test PRIVATE cxx_std_17)
    target_link_libraries(signal_channel_test PRIVATE
        signal_transfer
        GTest::gtest_main
    )
    gtest_discover_tests(signal_channel_test PROPERTIES TIMEOUT 10)

    add_test(
        NAME file_transfer_e2e
        COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_transfer.py"
                "$<TARGET_FILE:sender>"
                "$<TARGET_FILE:receiver>"
    )
    set_tests_properties(file_transfer_e2e PROPERTIES TIMEOUT 30)
endif()
