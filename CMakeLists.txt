cmake_minimum_required(VERSION 3.28)
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/VERSION" _tlr_version LIMIT_COUNT 1)
project(Tiloryta VERSION ${_tlr_version} DESCRIPTION "Tilemap and terrain data SDK" LANGUAGES CXX)

# Tiloryta — 독립 타일맵 · 지형 데이터 SDK. docs/ARCHITECTURE.md
#
# 타깃
#   Tiloryta::Tiloryta  코어. C++20, 외부 의존성 없음, 헤드리스
#   Tiloryta::IO        파일 · 편집용 JSON · 압축 · 외부 포맷 (Tiled JSON, CSV).
#                       공개 헤더는 C++20, 구현은 C++23 (Axiontela · Serivexa · Compressoryta)
#   tiloryta (실행 파일) 명령줄 도구

set(TILORYTA_IS_TOP_LEVEL ${PROJECT_IS_TOP_LEVEL})
option(TILORYTA_BUILD_SHARED "Build shared libraries instead of static ones" OFF)
option(TILORYTA_BUILD_IO "Build Tiloryta::IO (files, JSON, compression, Tiled/CSV interop)" ON)
option(TILORYTA_BUILD_TOOLS "Build the tiloryta command line tool (needs IO)" ${TILORYTA_BUILD_IO})
option(TILORYTA_BUILD_TESTS "Build tests" ${TILORYTA_IS_TOP_LEVEL})
option(TILORYTA_BUILD_SAMPLES "Build samples" ${TILORYTA_IS_TOP_LEVEL})
option(TILORYTA_BUILD_BENCHMARKS "Build benchmarks" ${TILORYTA_IS_TOP_LEVEL})
option(TILORYTA_INSTALL "Generate install rules" ON)
option(TILORYTA_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
option(TILORYTA_ENABLE_SANITIZERS "ASan (+UBSan on GCC/Clang)" OFF)
set(TILORYTA_SDK_MODE "PACKAGE" CACHE STRING "How to find Axiontela, Serivexa and Compressoryta: PACKAGE | SYSTEM")
set(TILORYTA_SDK_ARCHIVE_DIRS "${PROJECT_SOURCE_DIR}/.." CACHE STRING "Folders searched for SDK archives before downloading")
if(TILORYTA_BUILD_TOOLS AND NOT TILORYTA_BUILD_IO)
    message(FATAL_ERROR "Tiloryta: TILORYTA_BUILD_TOOLS needs TILORYTA_BUILD_IO")
endif()
if(TILORYTA_BUILD_SHARED)
    set(_tlr_type SHARED)
else()
    set(_tlr_type STATIC)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(cmake/TilorytaCompilerSettings.cmake)
include(cmake/SdkDependency.cmake)

# --- 버전 헤더 -----------------------------------------------------------------
set(TILORYTA_GENERATED_INCLUDE_DIR "${PROJECT_BINARY_DIR}/generated/include")
if(NOT DEFINED TILORYTA_GIT_COMMIT)
    set(TILORYTA_GIT_COMMIT "unknown")
    find_package(Git QUIET)
    if(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE _tlr_commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _tlr_git)
        if(_tlr_git EQUAL 0)
            set(TILORYTA_GIT_COMMIT "${_tlr_commit}")
        endif()
    endif()
endif()
configure_file(cmake/Version.hpp.in "${TILORYTA_GENERATED_INCLUDE_DIR}/tiloryta/core/Version.hpp" @ONLY)

function(tiloryta_configure_library target name)
    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME ${name} VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR})
    target_include_directories(${target} PUBLIC
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
        "$<BUILD_INTERFACE:${TILORYTA_GENERATED_INCLUDE_DIR}>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_compile_features(${target} PUBLIC cxx_std_20)
    target_compile_options(${target} PUBLIC "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>") # 공개 헤더의 주석이 UTF-8 이다
    target_link_libraries(${target} PRIVATE $<BUILD_INTERFACE:tiloryta_warnings>)
    if(TILORYTA_BUILD_SHARED)
        # 다른 자체 SDK 와 같은 방식: 내보내기 매크로 없이 모든 함수를 내보낸다
        set_target_properties(${target} PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE "$<$<CONFIG:Release>:/Zi>") # 심볼 패키지용 (코드 생성은 그대로)
        set_target_properties(${target} PROPERTIES COMPILE_PDB_NAME ${name} COMPILE_PDB_NAME_DEBUG ${name}d
            COMPILE_PDB_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/pdb/$<CONFIG>")
    endif()
endfunction()

# --- 코어 ----------------------------------------------------------------------
add_library(Tiloryta ${_tlr_type}
    src/core/Base.cpp
    src/core/Properties.cpp
    src/coordinate/Coordinate.cpp
    src/tile/Tile.cpp
    src/tileset/Tileset.cpp
    src/terrain/Terrain.cpp
    src/terrain/SubGrid.cpp
    src/layer/Layer.cpp
    src/map/Tilemap.cpp
    src/query/MapQuery.cpp
    src/autotile/AutoTile.cpp
    src/editing/Editing.cpp
    src/rendering/RenderData.cpp
    src/navigation/NavigationData.cpp
    src/validation/Validation.cpp
    src/serialization/Binary.cpp)
add_library(Tiloryta::Tiloryta ALIAS Tiloryta)
tiloryta_configure_library(Tiloryta Tiloryta)

# --- IO ------------------------------------------------------------------------
if(TILORYTA_BUILD_IO)
    tiloryta_find_sdk(Axiontela LOCKFILE "${PROJECT_SOURCE_DIR}/sdks.lock.json" MODE ${TILORYTA_SDK_MODE} COMPONENTS Base IO)
    tiloryta_find_sdk(Serivexa LOCKFILE "${PROJECT_SOURCE_DIR}/sdks.lock.json" MODE ${TILORYTA_SDK_MODE} COMPONENTS Json)
    tiloryta_find_sdk(Compressoryta LOCKFILE "${PROJECT_SOURCE_DIR}/sdks.lock.json" MODE ${TILORYTA_SDK_MODE})
    add_library(TilorytaIO ${_tlr_type} src/io/Json.cpp src/io/Files.cpp src/io/Compression.cpp
        src/interop/Csv.cpp src/interop/TiledJson.cpp)
    add_library(Tiloryta::IO ALIAS TilorytaIO)
    set_target_properties(TilorytaIO PROPERTIES EXPORT_NAME IO)
    tiloryta_configure_library(TilorytaIO TilorytaIO)
    # 의존 SDK 의 헤더가 std::expected 를 쓴다. 이 요구는 소비자에게 전파되지 않는다
    set_target_properties(TilorytaIO PROPERTIES CXX_STANDARD 23)
    target_link_libraries(TilorytaIO PUBLIC Tiloryta PRIVATE Axiontela::IO Serivexa::Json Compressoryta::Compressoryta)
endif()

if(TILORYTA_BUILD_TOOLS)
    add_subdirectory(tools/cli)
endif()
if(TILORYTA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(TILORYTA_BUILD_SAMPLES)
    enable_testing()
    add_subdirectory(samples)
endif()
if(TILORYTA_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
if(TILORYTA_INSTALL)
    include(cmake/TilorytaInstall.cmake)
endif()
