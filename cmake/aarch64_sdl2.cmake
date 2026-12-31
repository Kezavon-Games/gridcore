# SDL2 for the 64-bit handhelds: only to link against; each device loads its own.
# GRIDCORE_SDL2_AARCH64: a folder with include/SDL2/ and lib/libSDL2-2.0.so.0
#. We use only functions that SDL 2.0.10 has already.
if(NOT GRIDCORE_SDL2_AARCH64)
  set(GRIDCORE_SDL2_AARCH64 "$ENV{GRIDCORE_SDL2_AARCH64}")
endif()
set(GRIDCORE_SDL2_AARCH64 "${GRIDCORE_SDL2_AARCH64}" CACHE PATH "SDL2 for the aarch64 build")
if(NOT EXISTS "${GRIDCORE_SDL2_AARCH64}/lib/libSDL2-2.0.so.0")
  message(FATAL_ERROR "GRIDCORE_SDL2_AARCH64: no lib/libSDL2-2.0.so.0. See docs/build.md.")
endif()
add_library(SDL2::SDL2 SHARED IMPORTED)
set_target_properties(SDL2::SDL2 PROPERTIES
  IMPORTED_LOCATION "${GRIDCORE_SDL2_AARCH64}/lib/libSDL2-2.0.so.0"
  IMPORTED_SONAME "libSDL2-2.0.so.0"
  INTERFACE_INCLUDE_DIRECTORIES "${GRIDCORE_SDL2_AARCH64}/include/SDL2;${GRIDCORE_SDL2_AARCH64}/include")
# libSDL2 needs a newer C library than the toolchain's: that is the device's matter
target_link_options(SDL2::SDL2 INTERFACE "-Wl,--allow-shlib-undefined")
