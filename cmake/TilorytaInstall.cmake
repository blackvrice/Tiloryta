# 설치 · export. 빌드 트리와 설치 트리가 같은 타깃 이름 (Tiloryta::Tiloryta · Tiloryta::IO) 을 쓴다.
# tools/package.cmake 가 이 규칙으로 Debug + Release 를 한 패키지에 담는다.
set(TILORYTA_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/Tiloryta")

install(TARGETS Tiloryta EXPORT TilorytaTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
install(EXPORT TilorytaTargets NAMESPACE Tiloryta:: DESTINATION "${TILORYTA_CMAKE_INSTALL_DIR}" COMPONENT Development)
set(_tlr_libraries Tiloryta)
if(TILORYTA_BUILD_IO)
    # 따로 export 한다 — 코어만 쓰는 소비자는 다른 SDK 가 없어도 된다
    install(TARGETS TilorytaIO EXPORT TilorytaIOTargets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
    install(EXPORT TilorytaIOTargets NAMESPACE Tiloryta:: DESTINATION "${TILORYTA_CMAKE_INSTALL_DIR}" COMPONENT Development)
    list(APPEND _tlr_libraries TilorytaIO)
endif()
if(NOT WIN32 AND NOT APPLE)
    set_target_properties(${_tlr_libraries} PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()

install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/tiloryta" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}" COMPONENT Development
    FILES_MATCHING PATTERN "*.hpp")
install(FILES "${TILORYTA_GENERATED_INCLUDE_DIR}/tiloryta/core/Version.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/tiloryta/core" COMPONENT Development)
if(TILORYTA_BUILD_TOOLS)
    # 도구는 Release 하나만 넣는다
    if(NOT WIN32 AND NOT APPLE)
        set_target_properties(tiloryta_cli PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
    endif()
    install(TARGETS tiloryta_cli CONFIGURATIONS Release RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development)
endif()

# 디버그 심볼 — 별도 컴포넌트 Symbols
if(MSVC)
    install(DIRECTORY "${PROJECT_BINARY_DIR}/pdb/$<CONFIG>/" DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Symbols
        FILES_MATCHING PATTERN "*.pdb")
    if(TILORYTA_BUILD_SHARED)
        foreach(_t IN LISTS _tlr_libraries)
            install(FILES "$<TARGET_PDB_FILE:${_t}>" DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Symbols OPTIONAL)
        endforeach()
    endif()
endif()

file(READ "${PROJECT_SOURCE_DIR}/sdks.lock.json" _tlr_lock)
foreach(_sdk IN ITEMS Axiontela Serivexa Compressoryta)
    string(TOUPPER "${_sdk}" _up)
    string(JSON TILORYTA_${_up}_VERSION GET "${_tlr_lock}" sdks ${_sdk} version)
endforeach()
string(TOLOWER "${_tlr_type}" TILORYTA_LIBRARY_TYPE)
configure_package_config_file(cmake/TilorytaConfig.cmake.in "${PROJECT_BINARY_DIR}/TilorytaConfig.cmake"
    INSTALL_DESTINATION "${TILORYTA_CMAKE_INSTALL_DIR}")
# 0.x: MINOR 가 같아야 호환 (ABI 가 MINOR 마다 바뀔 수 있다)
write_basic_package_version_file("${PROJECT_BINARY_DIR}/TilorytaConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
install(FILES "${PROJECT_BINARY_DIR}/TilorytaConfig.cmake" "${PROJECT_BINARY_DIR}/TilorytaConfigVersion.cmake"
    "${PROJECT_SOURCE_DIR}/sdks.lock.json" "${PROJECT_SOURCE_DIR}/cmake/SdkDependency.cmake"
    DESTINATION "${TILORYTA_CMAKE_INSTALL_DIR}" COMPONENT Development)

install(FILES LICENSE README.md CHANGELOG.md ROADMAP.md VERSION DESTINATION "." COMPONENT Development)
install(FILES THIRD_PARTY_NOTICES.md DESTINATION "licenses" COMPONENT Development)
install(FILES LICENSE DESTINATION "licenses" RENAME Tiloryta-LICENSE.txt COMPONENT Development)
if(TILORYTA_BUILD_IO AND TILORYTA_BUILD_SHARED OR TILORYTA_BUILD_TOOLS)
    # 이 바이너리에는 다른 SDK 가 정적으로 들어 있다 (Compressoryta 는 zstd 등을 포함한다). SDK 패키지에 라이선스 파일이 있으면 함께 넣는다
    foreach(_sdk IN ITEMS Axiontela Serivexa Compressoryta)
        get_filename_component(_sdk_licenses "${${_sdk}_DIR}/../../../licenses" ABSOLUTE)
        if(EXISTS "${_sdk_licenses}")
            install(DIRECTORY "${_sdk_licenses}/" DESTINATION "licenses/${_sdk}" COMPONENT Development)
        endif()
    endforeach()
endif()
install(DIRECTORY "${PROJECT_SOURCE_DIR}/docs/" DESTINATION "docs" COMPONENT Development FILES_MATCHING PATTERN "*.md")
# 사용 예제 소스 (패키지만으로 빌드할 수 있는 독립 CMake 프로젝트)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/samples/" DESTINATION "share/tiloryta/samples" COMPONENT Development
    FILES_MATCHING PATTERN "*.cpp" PATTERN "*.hpp" PATTERN "CMakeLists.txt")

# tools/package.cmake 가 읽는 패키지 식별 정보
tiloryta_platform_id(_tlr_platform)
file(WRITE "${PROJECT_BINARY_DIR}/CMakeFiles/tiloryta-package-info.txt"
"VERSION=${PROJECT_VERSION}
PLATFORM=${_tlr_platform}
COMPILER_ID=${CMAKE_CXX_COMPILER_ID}
COMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}
ABI_TAG=${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
GIT_COMMIT=${TILORYTA_GIT_COMMIT}
LIBRARY_TYPE=${TILORYTA_LIBRARY_TYPE}
IO=${TILORYTA_BUILD_IO}
MSVC=${MSVC}
STATIC_RUNTIME=${TILORYTA_MSVC_STATIC_RUNTIME}
")
