set(CM_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../..")
set(FR_ROOT "${CM_ROOT}/../fabric")
idf_component_register(SRCS "main.c" "${CM_ROOT}/targets/common/client_demo.c" "${CM_ROOT}/targets/common/fir_client.c" "${CM_ROOT}/targets/common/resident_client.c"
 "${CM_ROOT}/src/service.c" "${CM_ROOT}/kernels/audio.c" "${CM_ROOT}/kernels/fft.c" "${CM_ROOT}/kernels/fields.c"
 "${CM_ROOT}/../graphics/kernels/src/gfx_kernels.c"
 "${FR_ROOT}/src/codec.c" "${FR_ROOT}/src/bank.c" "${FR_ROOT}/src/client.c"
 INCLUDE_DIRS "${CM_ROOT}/include" "${CM_ROOT}/kernels" "${CM_ROOT}/targets/common" "${FR_ROOT}/include" "${CM_ROOT}/../graphics/kernels/include"
 REQUIRES esp_driver_spi esp_driver_gpio esp_timer)
target_compile_definitions(${COMPONENT_LIB} PRIVATE CM_SOURCE_SHA="${CM_SOURCE_SHA}"
 CM_CLIENT_CRC_REPEATS=${CM_CLIENT_CRC_REPEATS} CM_CLIENT_FIR_MODE=${CM_CLIENT_FIR_MODE} CM_CLIENT_RESIDENT_MODE=${CM_CLIENT_RESIDENT_MODE})
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
