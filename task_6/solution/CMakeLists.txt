cmake_minimum_required(VERSION 3.24)

project(task6Monitor LANGUAGES C)

add_executable(monitor main.c monitor.c ui.c)
target_compile_features(monitor PRIVATE c_std_11)
