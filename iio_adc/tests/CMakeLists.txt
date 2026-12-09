add_executable(iio_adc_tests
    test_main.cpp
    test_iio_adc_result.cpp
    test_iio_adc_driver.cpp
)

target_link_libraries(iio_adc_tests
    PRIVATE
        iio_adc::iio_adc
        linux_io::harness
)

target_link_options(iio_adc_tests PRIVATE
    "LINKER:--wrap=pread"
    "LINKER:--wrap=open"
)

add_test(NAME iio_adc_tests COMMAND iio_adc_tests)
