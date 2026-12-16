cmake_minimum_required(VERSION 3.16)

project(daemon LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(daemon
    src/main.c
    src/files/file_scan.c
    src/files/file_processing.c
    src/files/file_tree.c
    src/snapshot/snapshot_capture.c
    src/snapshot/snapshot_diff.c
    src/snapshot/snapshot_restore.c
    src/monitor/monitor_timer.c
    src/monitor/monitor.c
    src/monitor/monitor_history.c
    src/monitor/monitor_report.c
    src/monitor/monitor_control.c
    src/monitor/daemonize.c
)
target_include_directories(daemon PRIVATE include)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(daemon PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(BUILD_TESTING "Enable integration tests" OFF)
if(BUILD_TESTING)
    enable_testing()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(
        NAME restore_previous_samples
        COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/restore_previous_samples_test.py"
                "$<TARGET_FILE:daemon>"
    )
    set_tests_properties(restore_previous_samples PROPERTIES TIMEOUT 30)
endif()
