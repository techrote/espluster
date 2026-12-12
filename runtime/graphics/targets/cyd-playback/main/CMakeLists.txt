set(GFX_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../..")
set(DISPLAY_ROOT "${GFX_ROOT}/display")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${DISPLAY_ROOT}/tools/embed_clip.py" "${GFX_ROOT}/codecs/codec_formats.py")
if(GFX_EMBEDDED_CLIP_HEADER)
  get_filename_component(CLIP_HEADER "${GFX_EMBEDDED_CLIP_HEADER}" ABSOLUTE)
  if(NOT EXISTS "${CLIP_HEADER}")
    message(FATAL_ERROR "GFX_EMBEDDED_CLIP_HEADER does not exist")
  endif()
else()
  set(CLIP_HEADER "${CMAKE_CURRENT_BINARY_DIR}/gfx_embedded_clips.h")
  execute_process(COMMAND "${PYTHON}" "${DISPLAY_ROOT}/tools/embed_clip.py"
    --builtin --output "${CLIP_HEADER}" RESULT_VARIABLE CLIP_RESULT
    OUTPUT_VARIABLE CLIP_RECEIPT ERROR_VARIABLE CLIP_ERROR)
  if(NOT CLIP_RESULT EQUAL 0)
    message(FATAL_ERROR "Builtin corpus generation failed: ${CLIP_ERROR}")
  endif()
endif()
idf_component_register(SRCS "main.c" "${DISPLAY_ROOT}/gfx_display.c"
  "${DISPLAY_ROOT}/dirty_regions.c" "${GFX_ROOT}/codecs/gfx_codecs.c"
  INCLUDE_DIRS "${DISPLAY_ROOT}" "${GFX_ROOT}/include" "${GFX_ROOT}/codecs"
  REQUIRES esp_driver_spi esp_driver_gpio esp_driver_uart esp_timer esp_system heap)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
  GFX_SOURCE_SHA="${GFX_SOURCE_SHA}"
  GFX_DISPLAY_PROFILE="${GFX_DISPLAY_PROFILE}"
  GFX_LCD_HZ=${GFX_LCD_HZ}
  GFX_EMBEDDED_CLIP_HEADER="${CLIP_HEADER}"
  GFX_ALLOW_EXPERIMENTAL_80MHZ=$<BOOL:${GFX_ALLOW_EXPERIMENTAL_80MHZ}>)
if(GFX_DISPLAY_PROFILE STREQUAL "CLASSIC_CYD_ILI9341")
  target_compile_definitions(${COMPONENT_LIB} PRIVATE
    GFX_LCD_SCLK=14 GFX_LCD_MOSI=13 GFX_LCD_DC=2 GFX_LCD_CS=15 GFX_LCD_BL=21)
else()
  foreach(pin SCLK MOSI DC CS BL)
    if(NOT DEFINED GFX_LCD_${pin} OR NOT GFX_LCD_${pin} MATCHES "^[0-9]+$")
      message(FATAL_ERROR "External SPI profile requires explicit GFX_LCD_${pin}; no pin inference")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE GFX_LCD_${pin}=${GFX_LCD_${pin}})
  endforeach()
endif()
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
