find_package(Threads REQUIRED)

add_executable(can_tests
    test_main.cpp
    test_can_result.cpp
    test_can_driver.cpp
)

target_link_libraries(can_tests
    PRIVATE
        can::can
        linux_io::harness
        Threads::Threads
)

target_link_options(can_tests PRIVATE
    "LINKER:--wrap=socket"
    "LINKER:--wrap=ioctl"
    "LINKER:--wrap=bind"
    "LINKER:--wrap=poll"
    "LINKER:--wrap=read"
    "LINKER:--wrap=write"
)

add_test(NAME can_tests COMMAND can_tests)
