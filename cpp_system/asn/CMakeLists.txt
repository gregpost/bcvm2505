# CMakeLists.txt
# Сборка утилиты под Windows/Linux

cmake_minimum_required(VERSION 3.15)
project(UDPUtility LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    add_compile_definitions(_WINSOCK_DEPRECATED_NO_WARNINGS)
endif()

add_executable(asn_simulator main.c)

if(WIN32)
    target_link_libraries(asn_simulator ws2_32)
endif()