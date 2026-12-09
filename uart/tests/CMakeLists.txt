add_executable(uart_tests
    test_main.cpp
    test_uart_result.cpp
    test_uart_driver.cpp
    test_uart_transport.cpp
)

target_link_libraries(uart_tests
    PRIVATE
        uart::uart
        linux_io::harness
)

target_include_directories(uart_tests
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_options(uart_tests PRIVATE
    "LINKER:--wrap=poll"
)

add_test(NAME uart_tests COMMAND uart_tests)
