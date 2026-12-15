cmake_minimum_required(VERSION 3.16)
project(task_7 LANGUAGES C)

find_package(Threads REQUIRED)

add_executable(task_7
    main.c
    ui.c
    requestProtocol.c

    client/client.c
    client/frontend/clientInput.c
    client/backend/clientTransmit.c
    client/backend/clientHandler.c

    server/server.c
    server/serverDispatcher.c
    server/serverExecutor.c
    server/threadsPool.c
    server/tasks/taskQueue.c
    server/frontend/serverTransmit.c
    server/frontend/serverResponse.c
    server/backend/serverHandler.c

    ../../common/helpers.c
    ../../common/ringBuffer.c
    ../../common/fileBuffer.c
    ../../common/ipc/unixSocket.c
)

set_target_properties(task_7 PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)

target_include_directories(task_7 PRIVATE . ../..)
if(DEFINED SOCKET_CONNECTION_PATH)
    target_compile_definitions(task_7 PRIVATE SOCKET_CONNECTION_PATH="${SOCKET_CONNECTION_PATH}")
endif()
target_compile_options(task_7 PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(task_7 PRIVATE Threads::Threads)
