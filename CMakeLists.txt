cmake_minimum_required(VERSION 3.16)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(linux-io
        VERSION 0.1.0
        DESCRIPTION "Board drivers: UART, SocketCAN, GPIO linehandle, IIO ADC"
        LANGUAGES CXX
    )
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()

set(LINUX_IO_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include")

option(LINUX_IO_BUILD_TESTING "Build UniqueFd host tests" OFF)

option(LINUX_IO_BUILD_UART "Build the UART driver" ON)
option(LINUX_IO_BUILD_CAN "Build the SocketCAN driver" ON)
option(LINUX_IO_BUILD_GPIO "Build the GPIO linehandle driver" ON)
option(LINUX_IO_BUILD_IIO_ADC "Build the IIO ADC driver" ON)

option(UART_BUILD_TESTING "Build UART host tests" OFF)
option(CAN_BUILD_TESTING "Build SocketCAN host tests" OFF)
option(GPIO_BUILD_TESTING "Build GPIO host tests" OFF)
option(IIO_ADC_BUILD_TESTING "Build IIO ADC host tests" OFF)

if((LINUX_IO_BUILD_TESTING OR UART_BUILD_TESTING OR CAN_BUILD_TESTING OR GPIO_BUILD_TESTING OR IIO_ADC_BUILD_TESTING)
        AND NOT CMAKE_CROSSCOMPILING)
    enable_testing()
    add_subdirectory(unit_test)
    add_subdirectory(tests)
endif()

if(LINUX_IO_BUILD_UART)
    add_subdirectory(uart)
endif()
if(LINUX_IO_BUILD_CAN)
    add_subdirectory(can)
endif()
if(LINUX_IO_BUILD_GPIO)
    add_subdirectory(gpio)
endif()
if(LINUX_IO_BUILD_IIO_ADC)
    add_subdirectory(iio_adc)
endif()
