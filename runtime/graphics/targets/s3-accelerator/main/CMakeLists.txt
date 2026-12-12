set(ESPL_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../..")
idf_component_register(SRCS "main.c"
    "${ESPL_ROOT}/runtime/compute/src/service.c"
    "${ESPL_ROOT}/runtime/compute/kernels/audio.c"
    "${ESPL_ROOT}/runtime/compute/kernels/fields.c"
    "${ESPL_ROOT}/runtime/compute/kernels/fft.c"
    "${ESPL_ROOT}/runtime/fabric/src/bank.c"
    "${ESPL_ROOT}/runtime/fabric/src/client.c"
    "${ESPL_ROOT}/runtime/fabric/src/codec.c"
    "${ESPL_ROOT}/runtime/graphics/kernels/src/gfx_kernels.c"
    INCLUDE_DIRS "." "../../common"
    "${ESPL_ROOT}/runtime/compute/include" "${ESPL_ROOT}/runtime/compute/kernels"
    "${ESPL_ROOT}/runtime/fabric/include" "${ESPL_ROOT}/runtime/graphics/kernels/include"
    REQUIRES esp_timer esp_system esp_hw_support heap freertos hal soc)
if(CONFIG_GFX_ENABLE_S3_PIE)
 target_sources(${COMPONENT_LIB} PRIVATE "${ESPL_ROOT}/runtime/graphics/kernels/src/gfx_kernels_s3.S")
 target_compile_definitions(${COMPONENT_LIB} PRIVATE GXK_ENABLE_S3_PIE=1)
endif()
if(DEFINED GFX_SOURCE_SHA)
 target_compile_definitions(${COMPONENT_LIB} PRIVATE GFX_SOURCE_SHA="${GFX_SOURCE_SHA}")
endif()
if(DEFINED GFX_ACCEL_PROFILE)
 target_compile_definitions(${COMPONENT_LIB} PRIVATE GFX_ACCEL_PROFILE="${GFX_ACCEL_PROFILE}")
endif()
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror -fno-fast-math)
