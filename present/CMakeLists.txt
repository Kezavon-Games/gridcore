# Renderer: reads the core state and the pack; no platform code.
add_library(gridcore_present STATIC pr_board.c pr_terrain.c pr_text.c pr_play.c pr_anim.c pr_font.c pr_hud.c pr_emit.c pr_camp.c pr_glyph.c pr_tip.c pr_controls.c pr_cap.c pr_sound.c pr_story.c pr_page.c pr_victory.c pr_blit.c pr_weather.c pr_custom.c pr_lang.c pr_texts.c pr_words.c pr_cover.c)
target_include_directories(gridcore_present PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gridcore_present PUBLIC gridcore_core gridcore_data gridcore_script m)
if(EXISTS ${CMAKE_SOURCE_DIR}/present/render_main.c) # not in the public copy
  add_executable(gridcore_render render_main.c)
  target_link_libraries(gridcore_render PRIVATE gridcore_present)
endif()
