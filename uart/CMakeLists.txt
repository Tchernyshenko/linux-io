add_library(uart STATIC
    src/uart_driver.cpp
)

add_library(uart::uart ALIAS uart)

target_include_directories(uart
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${LINUX_IO_INCLUDE_DIR}"
)

target_compile_features(uart PUBLIC cxx_std_17)

set_target_properties(uart PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    OUTPUT_NAME uart
)

if(UART_BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_subdirectory(tests)
endif()
