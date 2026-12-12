set(GFX_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../..")
set(FR_ROOT "${GFX_ROOT}/../fabric")
idf_component_register(SRCS "main.c" "characterise.c" "appliance.c" "gfx_memory_console.c"
  "${GFX_ROOT}/codecs/gfx_codecs.c" "${GFX_ROOT}/memory/gfx_memory_test.c"
  "${GFX_ROOT}/memory/gfx_block_store.c"
  "${FR_ROOT}/src/codec.c" "${FR_ROOT}/src/bank.c"
  INCLUDE_DIRS "." "${GFX_ROOT}/include" "${GFX_ROOT}/codecs"
  "${GFX_ROOT}/memory" "${FR_ROOT}/include"
  REQUIRES esp_timer esp_psram esp_driver_tsens esp_driver_usb_serial_jtag)
target_compile_definitions(${COMPONENT_LIB} PRIVATE GFX_SOURCE_SHA="${GFX_SOURCE_SHA}"
  GFX_MEMORY_PROFILE="${GFX_MEMORY_PROFILE}" GFX_MEMORY_APPLIANCE=${GFX_MEMORY_APPLIANCE})
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
