cmake_minimum_required(VERSION 3.10)
project(BCVM_Service)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build shared libraries" FORCE)
set(CMAKE_EXE_LINKER_FLAGS "-static")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Основной исполняемый файл (только main.cpp, все блоки объединены)
add_executable(yav_client 
    main.cpp
)

# Устанавливаем include директорию
target_include_directories(yav_client PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Опции для кросс-компиляции ARM
if(CMAKE_CROSSCOMPILING)
    message(STATUS "Cross-compilation detected!")
    message(STATUS "Target system: ${CMAKE_SYSTEM_NAME}")
    message(STATUS "Target processor: ${CMAKE_SYSTEM_PROCESSOR}")
    
    # Добавляем статическую линковку для ARM
    target_link_options(yav_client PRIVATE -static -static-libstdc++ -static-libgcc)
    
    # Оптимизации для ARM
    target_compile_options(yav_client PRIVATE 
        -march=armv7-a 
        -mtune=cortex-a9 
        -mfpu=neon 
        -mfloat-abi=hard
        -O2
    )
endif()

# Линковка pthread для UNIX-систем
if(UNIX)
    # Используем флаг -pthread вместо библиотеки для лучшей совместимости
    target_compile_options(yav_client PRIVATE -pthread)
    target_link_options(yav_client PRIVATE -pthread)
endif()

# Линковка ws2_32 для Windows
if(WIN32)
    target_link_libraries(yav_client ws2_32)
endif()

# Опции компиляции
if(MSVC)
    target_compile_options(yav_client PRIVATE /W4)
else()
    target_compile_options(yav_client PRIVATE 
        -Wall 
        -Wextra 
        -Wno-unused-parameter 
        -Wno-unknown-pragmas
        -Wno-format-security
    )
endif()

# Вывод информации о сборке
message(STATUS "Project: ${PROJECT_NAME}")
message(STATUS "C++ Standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "Output binary: yav_client")
message(STATUS "Source file: main.cpp (all code in single file)")