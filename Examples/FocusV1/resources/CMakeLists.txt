set(IGRAPHICS_SRC
  ${CMAKE_CURRENT_SOURCE_DIR}/img/gui_bg.png
  ${CMAKE_CURRENT_SOURCE_DIR}/img/knob_main.png
  ${CMAKE_CURRENT_SOURCE_DIR}/img/button_auto_capsule.png
)
set(RESOURCES ${IGRAPHICS_SRC})
include(${IPLUG2_ROOT}/cmake/IGraphics.cmake)
