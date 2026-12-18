# PicoSpace for the ClockworkPi PicoCalc (Raspberry Pi Pico 2 / Pico 2 W).
#   mkdir build && cd build
#   cmake .. -DPICO_SDK_PATH=/path/to/pico-sdk
#   make -j            -> build/picospace.uf2
cmake_minimum_required(VERSION 3.13)

if(NOT DEFINED PICO_BOARD)
  set(PICO_BOARD pico2_w)
endif()

include(pico_sdk_import.cmake)
project(picospace C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

file(GLOB APP_SRC ${CMAKE_CURRENT_LIST_DIR}/src/*.c)
add_executable(picospace ${APP_SRC} platform/picocalc/main.c platform/picocalc/sd_spi.c platform/picocalc/diskio.c
               third_party/fatfs/ff.c third_party/fatfs/ffunicode.c)
target_include_directories(picospace PRIVATE src platform/picocalc third_party/fatfs)
target_compile_options(picospace PRIVATE -O2 -Wall -Wno-unused-parameter -Wno-format-truncation)
target_link_libraries(picospace pico_stdlib hardware_spi hardware_i2c hardware_dma hardware_clocks hardware_vreg)
pico_set_printf_implementation(picospace compiler)
target_compile_definitions(picospace PRIVATE PICO_STACK_SIZE=0x2000 PICOSPACE_DEVICE=1)
pico_enable_stdio_usb(picospace 0)
pico_enable_stdio_uart(picospace 0)
pico_add_extra_outputs(picospace)
