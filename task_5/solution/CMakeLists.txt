cmake_minimum_required(VERSION 3.24)

project(signalTransfer LANGUAGES C)

set(transfer_config "${CMAKE_CURRENT_SOURCE_DIR}/transfer.conf")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${transfer_config}")
file(STRINGS "${transfer_config}" signal_path_line REGEX "^SIGNAL_SOCKET_PATH=")
if(NOT signal_path_line MATCHES "^SIGNAL_SOCKET_PATH=\"(/[A-Za-z0-9_./ -]+)\"$")
    message(FATAL_ERROR "Set SIGNAL_SOCKET_PATH to a double-quoted absolute path in transfer.conf")
endif()
set(signal_socket_path "${CMAKE_MATCH_1}")
string(LENGTH "${signal_socket_path}" signal_socket_path_length)
if(signal_socket_path_length GREATER 107)
    message(FATAL_ERROR "SIGNAL_SOCKET_PATH must fit in sockaddr_un.sun_path")
endif()

add_executable(ipcTransfer
    main.c
    fileTransfer/signalTransfer.c
    ../../common/fileBuffer.c
    ../../common/ipc/signal.c
)
target_compile_features(ipcTransfer PRIVATE c_std_11)
target_include_directories(ipcTransfer PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../.."
    "${CMAKE_CURRENT_SOURCE_DIR}/../../common"
)
target_compile_definitions(ipcTransfer PRIVATE SIGNAL_SOCKET_PATH="${signal_socket_path}")
