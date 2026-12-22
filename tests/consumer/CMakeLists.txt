# 패키지 소비자 시험 — 설치된 (또는 압축을 푼) Tiloryta 패키지만으로 빌드한다. 소스 트리를 보지 않는다.
#   cmake -S tests/consumer -B <build> -DCMAKE_PREFIX_PATH=<package dir>
cmake_minimum_required(VERSION 3.28)
project(TilorytaConsumer LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
option(CONSUMER_USE_IO "Use Tiloryta::IO" OFF)

if(CONSUMER_USE_IO)
    find_package(Tiloryta 0.1 CONFIG REQUIRED COMPONENTS IO)
else()
    find_package(Tiloryta CONFIG REQUIRED)
endif()
add_executable(MyGame main.cpp)
if(CONSUMER_USE_IO)
    target_link_libraries(MyGame PRIVATE Tiloryta::IO)
    target_compile_definitions(MyGame PRIVATE CONSUMER_USE_IO)
else()
    target_link_libraries(MyGame PRIVATE Tiloryta::Tiloryta)
endif()
if(WIN32 AND Tiloryta_LIBRARY_TYPE STREQUAL "shared")
    add_custom_command(TARGET MyGame POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:MyGame> $<TARGET_FILE_DIR:MyGame>
        COMMAND_EXPAND_LISTS)
endif()
enable_testing()
add_test(NAME consumer COMMAND MyGame)
