# Pack reader: used by present/ and script/; no platform code.
add_library(gridcore_data STATIC gd_pack.c gd_colors.c)
target_include_directories(gridcore_data PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
