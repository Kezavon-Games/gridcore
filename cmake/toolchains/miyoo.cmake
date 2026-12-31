# Miyoo Mini cross-compile toolchain (ARMv7-A, Cortex-A7, NEON, hard-float).
#
# Approved toolchain:
# the union miyoomini-toolchain v0.0.3 (GCC 8.3, arm-linux-gnueabihf), the same
# toolchain that OnionOS builds with. Set MIYOO_TOOLCHAIN to the folder that holds
# usr/bin/arm-linux-gnueabihf-gcc (for example ~/opt/miyoomini-toolchain).

if(NOT DEFINED ENV{MIYOO_TOOLCHAIN} AND NOT MIYOO_TOOLCHAIN)
  message(FATAL_ERROR
    "Set MIYOO_TOOLCHAIN (environment or -DMIYOO_TOOLCHAIN=...) to the Miyoo toolchain folder. "
    "See docs/build.md.")
endif()
if(NOT MIYOO_TOOLCHAIN)
  set(MIYOO_TOOLCHAIN "$ENV{MIYOO_TOOLCHAIN}")
endif()

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR armv7l)

set(_prefix "${MIYOO_TOOLCHAIN}/usr/bin/arm-linux-gnueabihf-")
set(CMAKE_C_COMPILER "${_prefix}gcc")
set(CMAKE_CXX_COMPILER "${_prefix}g++")
set(CMAKE_SYSROOT "${MIYOO_TOOLCHAIN}/usr/arm-linux-gnueabihf/sysroot")

set(CMAKE_C_FLAGS_INIT "-mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard")

set(CMAKE_FIND_ROOT_PATH "${CMAKE_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

