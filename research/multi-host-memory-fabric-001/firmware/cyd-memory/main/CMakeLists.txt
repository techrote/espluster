idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES esp_psram esp_timer heap)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
