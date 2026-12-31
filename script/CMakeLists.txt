# Script layer: embedded Lua 5.1 running the game's own scripts.
add_library(gridcore_script STATIC gs_script.c gs_engine.c gs_types.c gs_board.c gs_play.c gs_battle.c gs_save.c gs_fresh.c gs_campaign.c gs_player.c gs_achieve.c gs_voice.c gs_stats.c gs_tips.c gs_dump.c)
target_include_directories(gridcore_script PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gridcore_script PUBLIC lua51 gridcore_core)

add_executable(gridcore_script_probe gs_probe.c)
target_link_libraries(gridcore_script_probe PRIVATE gridcore_script)
if(EXISTS ${CMAKE_SOURCE_DIR}/script/gs_campaign_check.c) # not in the public copy
  add_executable(gridcore_campaign_check gs_campaign_check.c)
  target_link_libraries(gridcore_campaign_check PRIVATE gridcore_script)
endif()
add_executable(gridcore_campaign_run gs_campaign_run.c)
target_link_libraries(gridcore_campaign_run PRIVATE gridcore_script)
add_executable(gridcore_script_sweep gs_sweep.c)
target_link_libraries(gridcore_script_sweep PRIVATE gridcore_script)
