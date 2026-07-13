# CMakeLists.txt
# Сборка утилиты под Windows VS 2019

cmake_minimum_required(VERSION 3.15)
project(UDPUtility LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    add_compile_definitions(_WINSOCK_DEPRECATED_NO_WARNINGS)
endif()

add_executable(yals main.cpp)
target_link_libraries(yals ws2_32)