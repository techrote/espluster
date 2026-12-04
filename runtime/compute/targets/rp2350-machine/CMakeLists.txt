cmake_minimum_required(VERSION 3.16)
set(PICO_BOARD pico2 CACHE STRING "Reference clock only; custom SRAM/SWD article")
set(PICO_PLATFORM rp2350-arm-s CACHE STRING "")
if(NOT DEFINED PICO_SDK_PATH)
 set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
if(NOT PICO_SDK_PATH)
 message(FATAL_ERROR "Set PICO_SDK_PATH to the pinned SDK")
endif()
execute_process(COMMAND git -C ${PICO_SDK_PATH} rev-parse HEAD OUTPUT_VARIABLE sdk_sha OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT sdk_sha STREQUAL "a1438dff1d38bd9c65dbd693f0e5db4b9ae91779")
 message(FATAL_ERROR "Pico SDK revision mismatch: ${sdk_sha}")
endif()
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(espl_compute_machine C CXX ASM)
pico_sdk_init()
set(CMAKE_C_STANDARD 11)
option(CM_MACHINE_EXPERIMENTAL "Compile explicitly armed custom-board I/O candidate" OFF)
set(CM_SOURCE_SHA "unverified-local-build" CACHE STRING "Exact application source revision")
set(CM_ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(FR_ROOT ${CM_ROOT}/../fabric)
option(CM_QMI_ISO005_ENABLE "Compile hardware enable path for separately admitted ISO005 fixture only" OFF)
add_executable(espl_compute_machine main.c
 ${CM_ROOT}/src/service.c ${CM_ROOT}/src/transport.c ${CM_ROOT}/pico/cm_pio_link.c
 ${CM_ROOT}/memory/psram_guard.c ../rp2350-qmi/rp2350_qmi.c
 ${CM_ROOT}/kernels/audio.c ${CM_ROOT}/kernels/fields.c ${CM_ROOT}/kernels/fft.c
 ${FR_ROOT}/src/codec.c ${FR_ROOT}/src/bank.c ${FR_ROOT}/src/client.c)
target_include_directories(espl_compute_machine PRIVATE ${CM_ROOT}/include ${CM_ROOT}/kernels
 ${CM_ROOT}/memory ${CM_ROOT}/pico ${FR_ROOT}/include ../rp2350-qmi)
target_link_libraries(espl_compute_machine pico_stdlib hardware_pio hardware_dma hardware_gpio hardware_clocks hardware_sync m)
target_compile_options(espl_compute_machine PRIVATE -Wall -Wextra -Werror -fstack-usage)
target_compile_definitions(espl_compute_machine PRIVATE CM_QMI_ISO005_ENABLE=$<BOOL:${CM_QMI_ISO005_ENABLE}> CM_MACHINE_EXPERIMENTAL=$<BOOL:${CM_MACHINE_EXPERIMENTAL}>
 CM_QMI_EXPERIMENTAL=$<BOOL:${CM_MACHINE_EXPERIMENTAL}>
 CM_SOURCE_SHA="${CM_SOURCE_SHA}" PICO_RUNTIME_NO_INIT_PSRAM=1 PICO_AUTO_DETECT_PSRAM=0 PICO_AUTO_DETECT_PSRAM_CS=0)
pico_generate_pio_header(espl_compute_machine ${CM_ROOT}/pico/cm_spi_slot.pio)
pico_set_binary_type(espl_compute_machine no_flash)
pico_enable_stdio_usb(espl_compute_machine 0)
pico_enable_stdio_uart(espl_compute_machine 0)
pico_add_extra_outputs(espl_compute_machine)
