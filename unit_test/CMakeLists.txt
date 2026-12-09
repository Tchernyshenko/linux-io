add_library(linux_io_harness STATIC
    src/runner.cpp
)

add_library(linux_io::harness ALIAS linux_io_harness)

target_include_directories(linux_io_harness
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_compile_features(linux_io_harness PUBLIC cxx_std_17)

set_target_properties(linux_io_harness PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    OUTPUT_NAME linux_io_harness
)
