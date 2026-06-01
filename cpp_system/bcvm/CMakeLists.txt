cmake_minimum_required(VERSION 3.10)
project(YAV_Client C)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build shared libraries" FORCE)
set(CMAKE_EXE_LINKER_FLAGS "-static")
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(yav_client main.c)

target_include_directories(yav_client PRIVATE 
    ${CMAKE_CURRENT_SOURCE_DIR}
)