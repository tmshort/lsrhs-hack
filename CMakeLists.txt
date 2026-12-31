# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
cmake_minimum_required(VERSION 3.10)
project(hack_reconstruction C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra)
add_executable(hack
  src/globals.c src/port.c src/hack.cmd.c src/hack.obj.c src/hack.misc.c src/hack.lev.c
  src/hack.mon.c src/hack.mattk.c src/hack.move.c src/hack.inv.c src/hack.pri.c src/hack.save.c)
target_include_directories(hack PRIVATE src)
# The help text is found here when it is not in $HACKDIR or the current directory.
target_compile_definitions(hack PRIVATE HACK_DATADIR="${CMAKE_SOURCE_DIR}/data")
# the version command names the reconstruction and the latest git tag (fixed when cmake runs)
execute_process(COMMAND git describe --tags --always --dirty WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                OUTPUT_VARIABLE RECON_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT RECON_VERSION)
  set(RECON_VERSION unknown)
endif()
set_source_files_properties(src/hack.cmd.c PROPERTIES COMPILE_DEFINITIONS HACK_RECON_VERSION="${RECON_VERSION}")
# Data files (help text, manual) next to the build: run with HACKDIR pointing at a writable copy.
file(COPY data/ DESTINATION ${CMAKE_BINARY_DIR}/play)
