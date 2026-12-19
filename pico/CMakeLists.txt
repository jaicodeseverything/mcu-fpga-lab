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
add_executable(mcu_fpga_lab_pico main.c storage.c diskio.c usb_descriptors.c io.c wireless.c bt_runtime.c
    ../main/vsim.c "${CMAKE_BINARY_DIR}/fatfs/ff.c")
# Use generic 03h boot stage2 at CLKDIV=4 and extended XOSC startup delay so
# Pico / Pico W boards with alternate flash chips or slower crystals boot reliably.
pico_define_boot_stage2(bs2_generic_03h ${PICO_SDK_PATH}/src/rp2040/boot_stage2/boot2_generic_03h.S)
target_compile_definitions(bs2_generic_03h PRIVATE PICO_FLASH_SPI_CLKDIV=4)
pico_set_boot_stage2(mcu_fpga_lab_pico bs2_generic_03h)
target_compile_definitions(mcu_fpga_lab_pico PRIVATE PICO_XOSC_STARTUP_DELAY_MULTIPLIER=64)
target_include_directories(mcu_fpga_lab_pico PRIVATE . ../main "${CMAKE_BINARY_DIR}/fatfs")
target_link_libraries(mcu_fpga_lab_pico pico_stdlib pico_unique_id pico_cyw43_arch_lwip_poll
    pico_btstack_ble pico_btstack_classic pico_btstack_cyw43
    hardware_flash hardware_sync hardware_pwm hardware_clocks tinyusb_device)
pico_btstack_make_gatt_header(mcu_fpga_lab_pico PRIVATE "${CMAKE_CURRENT_LIST_DIR}/lab_bt.gatt")
pico_enable_stdio_usb(mcu_fpga_lab_pico 0)
pico_enable_stdio_uart(mcu_fpga_lab_pico 1)
pico_add_extra_outputs(mcu_fpga_lab_pico)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(TARGET mcu_fpga_lab_pico POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:mcu_fpga_lab_pico> ${CMAKE_CURRENT_BINARY_DIR}/firmware-raw.bin
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/make_uf2.py
        ${CMAKE_CURRENT_BINARY_DIR}/firmware-raw.bin ${CMAKE_CURRENT_BINARY_DIR}/MCU-FPGA-Lab-Pico-Pico-W.uf2
    VERBATIM)
