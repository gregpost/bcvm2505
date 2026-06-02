# CMakeLists.txt
# Сборка утилиты под Windows VS 2019

cmake_minimum_required(VERSION 3.15)
project(UDPUtility LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    add_compile_definitions(_WINSOCK_DEPRECATED_NO_WARNINGS)
endif()

add_executable(main main.c)
target_link_libraries(main ws2_32)