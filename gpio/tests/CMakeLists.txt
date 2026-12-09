add_executable(gpio_tests
    test_main.cpp
    test_gpio_result.cpp
    test_gpio_line.cpp
)

find_package(Threads REQUIRED)

target_link_libraries(gpio_tests
    PRIVATE
        gpio::gpio
        linux_io::harness
        Threads::Threads
)

# open/ioctl драйвера подменяются макетом ядра: на хосте нет доступного gpiochip.
target_link_options(gpio_tests PRIVATE
    "LINKER:--wrap=open"
    "LINKER:--wrap=ioctl"
)

add_test(NAME gpio_tests COMMAND gpio_tests)
