# Copyright (c) 2026 Antmicro <www.antmicro.com>
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Application snippets, e.g. hd-720p (west build ... -S hd-720p)
list(APPEND SNIPPET_ROOT ${CMAKE_CURRENT_LIST_DIR})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(grvl-zephyr-piano-roll)

target_sources(app PRIVATE
  src/main.cpp
  src/PianoRoll.cpp
  src/sequencer.c
  src/synth.c
  src/ui.cpp
  src/usb_audio.c
  src/usb_hid.c
)

file(GLOB_RECURSE ROMFS_FILES CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/romfs/*")

if(CONFIG_ROMFS_SUBSET_FONTS)
  execute_process(
    COMMAND ${PYTHON_EXECUTABLE} -c "import fontTools"
    RESULT_VARIABLE FONTTOOLS_MISSING OUTPUT_QUIET ERROR_QUIET)
  if(FONTTOOLS_MISSING)
    message(FATAL_ERROR "CONFIG_ROMFS_SUBSET_FONTS requires fonttools: "
                        "pip install fonttools (or disable the option)")
  endif()

  # romfs with the fonts subset, see scripts/stage_romfs.py
  set(STAGE_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/scripts/stage_romfs.py)
  set(ROMFS_DIR ${APPLICATION_BINARY_DIR}/romfs)
  set(ROMFS_DEPS ${ROMFS_DIR}.stamp)

  add_custom_command(
    OUTPUT ${ROMFS_DEPS}
    COMMAND ${PYTHON_EXECUTABLE} ${STAGE_SCRIPT}
            ${CMAKE_CURRENT_SOURCE_DIR}/romfs ${ROMFS_DIR}
    COMMAND ${CMAKE_COMMAND} -E touch ${ROMFS_DEPS}
    DEPENDS ${STAGE_SCRIPT} ${ROMFS_FILES}
    COMMENT "Staging romfs with subset fonts")
else()
  set(ROMFS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/romfs)
  set(ROMFS_DEPS ${ROMFS_FILES})
endif()

if(CONFIG_ROMFS_EMBEDDED)
  # romfs compiled into the firmware, see scripts/embed_romfs.py
  set(EMBED_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/scripts/embed_romfs.py)
  set(ROMFS_SOURCE ${APPLICATION_BINARY_DIR}/romfs_data.cpp)

  add_custom_command(
    OUTPUT ${ROMFS_SOURCE}
    COMMAND ${PYTHON_EXECUTABLE} ${EMBED_SCRIPT} ${ROMFS_DIR} ${ROMFS_SOURCE}
    DEPENDS ${EMBED_SCRIPT} ${ROMFS_DEPS}
    COMMENT "Embedding romfs")

  target_sources(app PRIVATE ${ROMFS_SOURCE})
  # The generated source includes src/romfs.h
  target_include_directories(app PRIVATE src)
endif()

if(CONFIG_SDCARD_IMAGE)
  find_program(MKE2FS NAMES mke2fs mkfs.ext2 REQUIRED)
  find_program(TRUNCATE NAMES truncate REQUIRED)

  set(SDCARD_GENSCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/scripts/sdcard.sh)
  set(SDCARD_IMG_NAME zephyr.sdcard.img)
  set(SDCARD_IMG_FILE ${APPLICATION_BINARY_DIR}/zephyr/${SDCARD_IMG_NAME})

  add_custom_command(
    OUTPUT ${SDCARD_IMG_FILE}
    COMMAND ${SDCARD_GENSCRIPT} ${CONFIG_SDCARD_IMAGE_SIZE}
            ${ROMFS_DIR} ${APPLICATION_BINARY_DIR}
    DEPENDS ${SDCARD_GENSCRIPT} ${ROMFS_DEPS}
    COMMENT "Generating SD card image ${SDCARD_IMG_NAME}")

  add_custom_target(sdcard DEPENDS ${SDCARD_IMG_FILE})

  add_dependencies(app sdcard)
endif() # CONFIG_SDCARD_IMAGE
