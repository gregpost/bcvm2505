cmake_minimum_required(VERSION 3.10)
project(bcvm)
set(CMAKE_CXX_STANDARD 11)

if(NOT TARGET_NAME)
    set(TARGET_NAME bcvm)
endif()
add_executable(${TARGET_NAME} main.cpp)