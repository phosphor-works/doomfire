# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# doomfire: a C port of DOOM-fire-zig, the terminal load of the Afterglow
# benchmark. The Makefile builds the same program with no CMake.

cmake_minimum_required(VERSION 3.16)
project(doomfire LANGUAGES C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()
# -O2, also for Release (CMake's default there is -O3).
set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG")

add_executable(doomfire doomfire.c)
set_target_properties(doomfire PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_compile_definitions(doomfire PRIVATE _POSIX_C_SOURCE=200809L)
target_compile_options(doomfire PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
                                        -Wstrict-prototypes -Wmissing-prototypes -Wcast-qual -Wvla)
target_link_libraries(doomfire PRIVATE m)

include(GNUInstallDirs)
install(TARGETS doomfire RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
