# Tiloryta 샘플. 소스 트리 안과 설치 패키지 밖 (독립 프로젝트) 모두에서 빌드된다.
#   독립 빌드: cmake -S <package>/share/tiloryta/samples -B build -DCMAKE_PREFIX_PATH=<package>
# 모든 샘플은 창 없이 실행되고, 기대한 결과가 아니면 0 이 아닌 종료 코드를 낸다.
if(NOT TARGET Tiloryta::Tiloryta)
    cmake_minimum_required(VERSION 3.28)
    project(TilorytaSamples LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
    find_package(Tiloryta 0.1 CONFIG REQUIRED OPTIONAL_COMPONENTS IO)
    enable_testing()
endif()

foreach(_tlr_sample IN ITEMS BasicTilemap MultiLayer IsometricMap HexagonalMap ChunkMap AutoTile MapEditing RTSMap TycoonMap)
    set(_tlr_target "sample_${_tlr_sample}")
    add_executable(${_tlr_target} ${_tlr_sample}/main.cpp)
    target_include_directories(${_tlr_target} PRIVATE common)
    target_link_libraries(${_tlr_target} PRIVATE Tiloryta::Tiloryta)
    set(_tlr_args "")
    if(TARGET Tiloryta::IO AND _tlr_sample MATCHES "^(BasicTilemap|ChunkMap|RTSMap)$")
        # 인자로 폴더를 주면 맵을 파일로 저장한다
        target_link_libraries(${_tlr_target} PRIVATE Tiloryta::IO)
        target_compile_definitions(${_tlr_target} PRIVATE SAMPLE_HAS_IO)
        set(_tlr_args "${CMAKE_CURRENT_BINARY_DIR}/output/${_tlr_sample}")
    endif()
    add_test(NAME ${_tlr_target} COMMAND ${_tlr_target} ${_tlr_args})
    set_tests_properties(${_tlr_target} PROPERTIES LABELS sample)
    if(WIN32 AND Tiloryta_LIBRARY_TYPE STREQUAL "shared")
        add_custom_command(TARGET ${_tlr_target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:${_tlr_target}> $<TARGET_FILE_DIR:${_tlr_target}>
            COMMAND_EXPAND_LISTS)
    endif()
endforeach()
