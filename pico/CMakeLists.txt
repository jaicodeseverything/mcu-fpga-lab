cmake_minimum_required(VERSION 3.20)
set(PICO_NO_PICOTOOL 1 CACHE BOOL "Use the bundled UF2 packer")
set(PICO_BOARD pico_w CACHE STRING "Pico board")
if(NOT PICO_BOARD STREQUAL "pico_w")
    message(FATAL_ERROR "This port currently targets pico_w only")
endif()
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(mcu_fpga_lab_pico C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()
set(FATFS_DIR "${PICO_SDK_PATH}/lib/tinyusb/lib/fatfs/source")
if(NOT EXISTS "${FATFS_DIR}/ff.c")
    message(FATAL_ERROR "Initialize the pico-sdk tinyusb submodule")
endif()
# FatFs includes ffconf.h beside ff.c, so stage the SDK sources with our configuration.
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/fatfs")
foreach(file ff.c ff.h diskio.h)
    configure_file("${FATFS_DIR}/${file}" "${CMAKE_BINARY_DIR}/fatfs/${file}" COPYONLY)
endforeach()
configure_file(ffconf.h "${CMAKE_BINARY_DIR}/fatfs/ffconf.h" COPYONLY)
add_executable(mcu_fpga_lab_pico main.c storage.c diskio.c usb_descriptors.c io.c wireless.c
    ../main/vsim.c "${CMAKE_BINARY_DIR}/fatfs/ff.c")
target_include_directories(mcu_fpga_lab_pico PRIVATE . ../main "${CMAKE_BINARY_DIR}/fatfs")
target_link_libraries(mcu_fpga_lab_pico pico_stdlib pico_unique_id pico_cyw43_arch_lwip_poll
    hardware_flash hardware_sync hardware_pwm hardware_clocks tinyusb_device)
pico_enable_stdio_usb(mcu_fpga_lab_pico 0)
pico_enable_stdio_uart(mcu_fpga_lab_pico 1)
pico_add_extra_outputs(mcu_fpga_lab_pico)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(TARGET mcu_fpga_lab_pico POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:mcu_fpga_lab_pico> ${CMAKE_CURRENT_BINARY_DIR}/firmware-raw.bin
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/make_uf2.py
        ${CMAKE_CURRENT_BINARY_DIR}/firmware-raw.bin ${CMAKE_CURRENT_BINARY_DIR}/MCU-FPGA-Lab-Pico-Pico-W.uf2
    VERBATIM)
