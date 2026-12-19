cmake_minimum_required(VERSION 3.13)
set(PICO_BOARD yd_rp2040_4m)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(disp C CXX ASM)
pico_sdk_init()

add_executable(disp ew50669fcwu.c main.c)
target_link_libraries(disp pico_bootsel_via_double_reset pico_stdlib 
  hardware_dma hardware_pio)
pico_generate_pio_header(disp ${CMAKE_CURRENT_LIST_DIR}/ew50669fcwu.pio)
pico_enable_stdio_usb(disp 1)
pico_enable_stdio_uart(disp 0)
pico_add_extra_outputs(disp)
