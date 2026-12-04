# Copyright (c) 2026 Antmicro <www.antmicro.com>
# SPDX-License-Identifier: Apache-2.0
#
# Desktop (SDL2) preview of the piano roll, for trying out the GUI and the
# sound locally. Shares the GUI, widget, sequencer and synth with ../app.

cmake_minimum_required(VERSION 3.20)
project(piano_roll_desktop LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

# Only the SDL desktop backend of grvl, the native (DRM) one is not needed
set(GRVL_LINUX_NATIVE OFF CACHE BOOL "" FORCE)
set(GRVL_LINUX_DESKTOP ON CACHE BOOL "" FORCE)

set(GRVL_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../modules/grvl" CACHE PATH "grvl sources")
add_subdirectory(${GRVL_SOURCE_DIR} grvl)

find_package(SDL2 REQUIRED)
find_package(Threads REQUIRED)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../app")

add_executable(piano_roll
  main.cpp
  port_posix.c
  sdl_audio.c
  ${APP_DIR}/src/PianoRoll.cpp
  ${APP_DIR}/src/sequencer.c
  ${APP_DIR}/src/synth.c
  ${APP_DIR}/src/ui.cpp
)

target_include_directories(piano_roll PRIVATE ${APP_DIR}/src)

# GUI layout and window size, as selected by CONFIG_APP_LAYOUT_* on the board
set(PIANO_ROLL_LAYOUT "SD" CACHE STRING "GUI layout: SD (640x480), HD (1280x720), FHD (1920x1080), 3X2 (1080x720)")
set_property(CACHE PIANO_ROLL_LAYOUT PROPERTY STRINGS SD HD FHD 3X2)
set(LAYOUT_SD  640  480  gui.xml)
set(LAYOUT_HD  1280 720  gui-hd.xml)
set(LAYOUT_FHD 1920 1080 gui-fhd.xml)
set(LAYOUT_3X2 1080 720  gui-3x2.xml)
if(NOT DEFINED LAYOUT_${PIANO_ROLL_LAYOUT})
  message(FATAL_ERROR "Unknown PIANO_ROLL_LAYOUT ${PIANO_ROLL_LAYOUT}, use SD, HD, FHD or 3X2")
endif()
list(GET LAYOUT_${PIANO_ROLL_LAYOUT} 0 LAYOUT_WIDTH)
list(GET LAYOUT_${PIANO_ROLL_LAYOUT} 1 LAYOUT_HEIGHT)
list(GET LAYOUT_${PIANO_ROLL_LAYOUT} 2 LAYOUT_XML)
target_compile_definitions(piano_roll PRIVATE
  CONFIG_APP_LAYOUT_${PIANO_ROLL_LAYOUT}=1
  PIANO_ROLL_WIDTH=${LAYOUT_WIDTH}
  PIANO_ROLL_HEIGHT=${LAYOUT_HEIGHT}
  "PIANO_ROLL_GUI_XML=\"${LAYOUT_XML}\"")
# Use the romfs with subset fonts, as on the board (see app/scripts/stage_romfs.py)
option(PIANO_ROLL_SUBSET_FONTS "Subset the romfs fonts like the SD card image does" ON)

if(PIANO_ROLL_SUBSET_FONTS)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  execute_process(
    COMMAND ${Python3_EXECUTABLE} -c "import fontTools"
    RESULT_VARIABLE FONTTOOLS_MISSING OUTPUT_QUIET ERROR_QUIET)
  if(FONTTOOLS_MISSING)
    message(FATAL_ERROR "PIANO_ROLL_SUBSET_FONTS requires fonttools: "
                        "pip install fonttools (or -DPIANO_ROLL_SUBSET_FONTS=OFF)")
  endif()

  file(GLOB_RECURSE ROMFS_FILES CONFIGURE_DEPENDS "${APP_DIR}/romfs/*")
  set(STAGE_SCRIPT ${APP_DIR}/scripts/stage_romfs.py)
  set(ROMFS_DIR ${CMAKE_CURRENT_BINARY_DIR}/romfs)

  add_custom_command(
    OUTPUT ${ROMFS_DIR}.stamp
    COMMAND ${Python3_EXECUTABLE} ${STAGE_SCRIPT} ${APP_DIR}/romfs ${ROMFS_DIR}
    COMMAND ${CMAKE_COMMAND} -E touch ${ROMFS_DIR}.stamp
    DEPENDS ${STAGE_SCRIPT} ${ROMFS_FILES}
    COMMENT "Staging romfs with subset fonts")
  add_custom_target(romfs DEPENDS ${ROMFS_DIR}.stamp)
  add_dependencies(piano_roll romfs)
else()
  set(ROMFS_DIR ${APP_DIR}/romfs)
endif()

# Compile the assets into the binary, as on the board (see app/scripts/embed_romfs.py)
option(PIANO_ROLL_EMBED_ROMFS "Embed romfs in the binary like the firmware does" ON)

if(PIANO_ROLL_EMBED_ROMFS)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(EMBED_SCRIPT ${APP_DIR}/scripts/embed_romfs.py)
  set(ROMFS_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/romfs_data.cpp)

  if(PIANO_ROLL_SUBSET_FONTS)
    set(ROMFS_DEPS ${ROMFS_DIR}.stamp)
  else()
    file(GLOB_RECURSE ROMFS_DEPS CONFIGURE_DEPENDS "${APP_DIR}/romfs/*")
  endif()

  add_custom_command(
    OUTPUT ${ROMFS_SOURCE}
    COMMAND ${Python3_EXECUTABLE} ${EMBED_SCRIPT} ${ROMFS_DIR} ${ROMFS_SOURCE}
    DEPENDS ${EMBED_SCRIPT} ${ROMFS_DEPS}
    COMMENT "Embedding romfs")

  target_sources(piano_roll PRIVATE ${ROMFS_SOURCE})
  target_compile_definitions(piano_roll PRIVATE PIANO_ROLL_EMBED_ROMFS)
endif()

target_compile_definitions(piano_roll PRIVATE "ROMFS_PATH=\"${ROMFS_DIR}\"")
target_compile_options(piano_roll PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(piano_roll PRIVATE grvl SDL2::SDL2 Threads::Threads m)
