cmake_minimum_required(VERSION 3.15)
project(IPlugEffect CXX)

if(NOT DEFINED IPLUG2_ROOT)
  message(FATAL_ERROR "Define -DIPLUG2_ROOT (e.g. C:/iPlug2)")
endif()
if(NOT DEFINED VST3_SDK_ROOT)
  set(VST3_SDK_ROOT "${IPLUG2_ROOT}/Dependencies/IPlug/VST3_SDK")
endif()

# Try GPUAudio wrapper first, then official helpers
set(_CANDIDATES
  "${IPLUG2_ROOT}/cmake/IPlug2.cmake"    # GPUAudio wrapper (if downloaded)
  "${IPLUG2_ROOT}/cmake/IPlug.cmake"     # Official helper
  "${IPLUG2_ROOT}/iPlug2.cmake"
  "${IPLUG2_ROOT}/common.cmake"
)

set(_FOUND "")
foreach(f ${_CANDIDATES})
  message(STATUS "Probing iPlug2 cmake: ${f}")
  if(EXISTS "${f}")
    set(_FOUND "${f}")
    break()
  endif()
endforeach()
if(_FOUND STREQUAL "")
  message(FATAL_ERROR "No iPlug2 cmake entry found under ${IPLUG2_ROOT}/cmake. Use OneClick_Focus_Setup.bat to fetch helpers.")
endif()
include("${_FOUND}")
message(STATUS "Using iPlug2 cmake: ${_FOUND}")

iplug_add_plugin(IPlugEffect
  PLUG_NAME "IPlugEffect"
  PLUG_MFR "AcmeInc"
  PLUG_VERSION 0x00010000
  PLUG_UNIQUE_ID IPEF
  PLUG_MFR_ID Acme
  PLUG_CLASS_NAME IPlugEffect
  PLUG_HAS_UI 1
  PLUG_WIDTH 1040
  PLUG_HEIGHT 520
  PLUG_FPS 60
  PLUG_BUNDLE_NAME "IPlugEffect"
  PLUG_ENTRY IPlugEffect_Entry
  PLUG_VIEW_ENTRY IPlugEffect_ViewEntry
  PLUG_SHARED_RESOURCES 0
)

iplug_target_add_source(IPlugEffect
  IPlugEffect.cpp
  IPlugEffect.h
)

add_subdirectory(resources)
