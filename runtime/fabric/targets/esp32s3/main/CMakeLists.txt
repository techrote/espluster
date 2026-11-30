set(FR_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../..")
idf_component_register(SRCS "main.c" "${FR_ROOT}/targets/smoke.c"
  "${FR_ROOT}/src/codec.c" "${FR_ROOT}/src/bank.c" "${FR_ROOT}/src/client.c"
  "${FR_ROOT}/src/router.c" "${FR_ROOT}/src/fd.c" "${FR_ROOT}/src/master.c"
  INCLUDE_DIRS "${FR_ROOT}/include" "${FR_ROOT}/targets")
