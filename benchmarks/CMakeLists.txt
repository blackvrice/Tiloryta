add_executable(tiloryta_bench main.cpp)
target_link_libraries(tiloryta_bench PRIVATE Tiloryta::Tiloryta tiloryta_warnings)
if(TILORYTA_BUILD_IO)
    # 파일과 압축까지 잰다
    target_link_libraries(tiloryta_bench PRIVATE Tiloryta::IO)
    target_compile_definitions(tiloryta_bench PRIVATE BENCH_HAS_IO)
endif()
target_compile_definitions(tiloryta_bench PRIVATE "TILORYTA_BENCH_CONFIG=\"$<CONFIG>\"")
