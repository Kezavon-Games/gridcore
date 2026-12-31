# 64-bit ARM handhelds (session 89):
# Arm's GNU toolchain 9.2-2019.12 (aarch64-none-linux-gnu, glibc 2.30: older than
# the C library of every current handheld system). Set AARCH64_TOOLCHAIN to its folder
# and GRIDCORE_SDL2_AARCH64 to the folder with SDL2.
if(NOT AARCH64_TOOLCHAIN)
  set(AARCH64_TOOLCHAIN "$ENV{AARCH64_TOOLCHAIN}")
endif()
if(NOT AARCH64_TOOLCHAIN)
  message(FATAL_ERROR "Set AARCH64_TOOLCHAIN to the toolchain folder. See docs/build.md.")
endif()
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER "${AARCH64_TOOLCHAIN}/bin/aarch64-none-linux-gnu-gcc")
# runs on every ARMv8 chip, scheduled for the Cortex-A35 and A53 of the small ones
set(CMAKE_C_FLAGS_INIT "-march=armv8-a -mtune=cortex-a35")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
