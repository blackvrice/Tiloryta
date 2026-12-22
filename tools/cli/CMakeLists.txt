add_executable(tiloryta_cli main.cpp)
# Debug 접미사 없이 언제나 tiloryta. 패키지에는 Release 만 넣는다
set_target_properties(tiloryta_cli PROPERTIES OUTPUT_NAME tiloryta CXX_STANDARD 23)
target_link_libraries(tiloryta_cli PRIVATE Tiloryta::IO Serivexa::Json tiloryta_warnings)
