# Headless simulation core: pure C11, no platform code.
add_library(gridcore_core STATIC gc_state.c gc_text.c gc_move.c gc_effect.c gc_turn.c gc_replay.c gc_ai.c)
target_include_directories(gridcore_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
