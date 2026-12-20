cmake_minimum_required(VERSION 3.13)
set(PICO_BOARD yd_rp2040_4m)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(hppanel C CXX ASM)
pico_sdk_init()

add_executable(hppanel a027dn01.c button.c main.c hp8600ui.c)
target_link_libraries(hppanel pico_bootsel_via_double_reset pico_stdlib
  pico_status_led hardware_clocks hardware_dma hardware_pio hardware_spi)
pico_generate_pio_header(hppanel ${CMAKE_CURRENT_LIST_DIR}/a027dn01.pio)
pico_enable_stdio_usb(hppanel 1)
pico_enable_stdio_uart(hppanel 0)
pico_add_extra_outputs(hppanel)
