add_executable(unique_fd_tests
    test_main.cpp
    test_unique_fd.cpp
)

target_link_libraries(unique_fd_tests
    PRIVATE
        linux_io::harness
)

target_include_directories(unique_fd_tests
    PRIVATE
        "${LINUX_IO_INCLUDE_DIR}"
)

add_test(NAME unique_fd_tests COMMAND unique_fd_tests)
