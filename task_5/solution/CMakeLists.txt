cmake_minimum_required(VERSION 3.24)

project(signalTransfer LANGUAGES C)

add_executable(ipcTransfer
    main.c
    fileTransfer/signalTransfer.c
)
target_compile_features(ipcTransfer PRIVATE c_std_11)
