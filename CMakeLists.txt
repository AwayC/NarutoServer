cmake_minimum_required(VERSION 3.30)
project(NarutoServer)

set(CMAKE_CXX_STANDARD 20)

add_subdirectory(third-party/libuv)

add_library(NarutoServer
    src/core/server.cpp
    src/core/server.h
    src/core/kcp_server.cpp
    src/core/kcp_server.h
    src/core/ssmgr.cpp
    src/core/ssmgr.h
    src/core/session.cpp
    src/core/session.h

    src/game/room.cpp
    src/game/room.h
    src/game/stater.cpp
    src/game/stater.h

)

target_include_directories(NarutoServer PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/
)

target_link_libraries(NarutoServer
    uv_a
)

add_executable(main main.cpp)

target_link_libraries(main
    NarutoServer
)

