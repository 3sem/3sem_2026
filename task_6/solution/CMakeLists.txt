cmake_minimum_required(VERSION 3.24)

project(task6Monitor LANGUAGES C)

add_executable(monitor
    main.c
    monitor.c
    ui.c
    ../../common/linuxCmd.c
    ../../common/daemon/daemon.c
    ../../common/daemon/daemon-control.c
)
target_compile_features(monitor PRIVATE c_std_11)
target_include_directories(monitor PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../..")
