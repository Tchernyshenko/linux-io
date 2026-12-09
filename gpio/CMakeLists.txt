# Имя цели board_gpio: в everest-core уже есть цель gpio.
add_library(board_gpio STATIC
    src/gpio_line.cpp
)

add_library(gpio::gpio ALIAS board_gpio)

target_include_directories(board_gpio
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${LINUX_IO_INCLUDE_DIR}"
)

target_compile_features(board_gpio PUBLIC cxx_std_17)

set_target_properties(board_gpio PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    OUTPUT_NAME board_gpio
)

if(GPIO_BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_subdirectory(tests)
endif()
