cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED PICO_SDK_PATH)
  set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
if(NOT PICO_SDK_PATH)
  message(FATAL_ERROR "Set PICO_SDK_PATH to pinned SDK")
endif()
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(espl_transport003_rp C CXX ASM)
pico_sdk_init()
set(FR_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
set(BT_SOURCE_SHA "unverified-local-build" CACHE STRING "Exact source revision recorded by evaluator build")
add_executable(fabric_transport003_rp main.c ../src/bench3.c
  ${FR_ROOT}/src/codec.c ${FR_ROOT}/src/bank.c ${FR_ROOT}/src/client.c
  ${FR_ROOT}/src/fd.c ${FR_ROOT}/src/master.c)
target_include_directories(fabric_transport003_rp PRIVATE ${FR_ROOT}/include ../include)
target_link_libraries(fabric_transport003_rp pico_stdlib hardware_spi hardware_dma hardware_sync)
target_compile_definitions(fabric_transport003_rp PRIVATE
  BT_SOURCE_SHA="${BT_SOURCE_SHA}" BT_BOARD="${PICO_BOARD}"
  PICO_RUNTIME_NO_INIT_PSRAM=1 PICO_AUTO_DETECT_PSRAM=0 PICO_AUTO_DETECT_PSRAM_CS=0)
# Conventional Pico/Pico2 reference boards with their ordinary boot NOR;
# data/workload only uses internal SRAM. Never load this on flashless MT-A/B.
pico_enable_stdio_usb(fabric_transport003_rp 1)
pico_enable_stdio_uart(fabric_transport003_rp 0)
pico_add_extra_outputs(fabric_transport003_rp)
