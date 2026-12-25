cmake_minimum_required(VERSION 3.12)
set(PICO_BOARD yd_rp2040_4m)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(nxp C CXX ASM)
pico_sdk_init()

add_executable(nxp icp.c main.c)
target_link_libraries(nxp pico_bootsel_via_double_reset pico_stdlib
  pico_status_led)
pico_enable_stdio_usb(nxp 1)
pico_enable_stdio_uart(nxp 0)
pico_add_extra_outputs(nxp)
