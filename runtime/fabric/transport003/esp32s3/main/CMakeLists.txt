set(FR_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../..")
idf_component_register(SRCS "main.c" "${FR_ROOT}/transport003/src/bench3.c"
 "${FR_ROOT}/src/codec.c" "${FR_ROOT}/src/bank.c" "${FR_ROOT}/src/client.c"
 "${FR_ROOT}/src/fd.c" "${FR_ROOT}/src/master.c"
 INCLUDE_DIRS "${FR_ROOT}/include" "${FR_ROOT}/transport003/include"
 REQUIRES esp_driver_spi esp_driver_gpio esp_timer)
target_compile_definitions(${COMPONENT_LIB} PRIVATE BT_SOURCE_SHA="${BT_SOURCE_SHA}")
