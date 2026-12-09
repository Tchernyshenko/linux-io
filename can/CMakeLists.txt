# Имя цели board_can: короткое имя can легко столкнуть с чужой целью.
add_library(board_can STATIC
    src/can_driver.cpp
)

add_library(can::can ALIAS board_can)

target_include_directories(board_can
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${LINUX_IO_INCLUDE_DIR}"
)

target_compile_features(board_can PUBLIC cxx_std_17)

set_target_properties(board_can PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    OUTPUT_NAME board_can
)

if(CAN_BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_subdirectory(tests)
endif()
