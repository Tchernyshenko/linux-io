add_library(iio_adc STATIC
    src/iio_adc_driver.cpp
)

add_library(iio_adc::iio_adc ALIAS iio_adc)

target_include_directories(iio_adc
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${LINUX_IO_INCLUDE_DIR}"
)

target_compile_features(iio_adc PUBLIC cxx_std_17)

set_target_properties(iio_adc PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    OUTPUT_NAME iio_adc
)

if(IIO_ADC_BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_subdirectory(tests)
endif()
