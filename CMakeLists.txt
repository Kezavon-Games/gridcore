cmake_minimum_required(VERSION 3.20)
# the version of the downloads (tools/release.py reads it here)
project(gridcore VERSION 0.5.0 LANGUAGES C)
add_compile_definitions(GRIDCORE_VERSION="${PROJECT_VERSION}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(GRIDCORE_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

if(GRIDCORE_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

enable_testing()

if(CMAKE_CROSSCOMPILING)
  # No build-machine paths in device binaries; the launch script sets LD_LIBRARY_PATH.
  set(CMAKE_SKIP_RPATH ON)
  if(CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    include(cmake/aarch64_sdl2.cmake)
  else()
    include(cmake/miyoo_sdl2.cmake OPTIONAL)
  endif()
endif()

add_subdirectory(core)
add_subdirectory(third_party/lua-5.1.5)
add_subdirectory(third_party/stb)
add_subdirectory(script)
add_subdirectory(data)
add_subdirectory(present)
add_subdirectory(platform)

add_executable(test_core_state tests/core/test_state.c)
target_link_libraries(test_core_state PRIVATE gridcore_core)
add_test(NAME core.state COMMAND test_core_state)

# Every recorded state loads into the core and writes back identically.
file(GLOB GRIDCORE_FIXTURES ${CMAKE_SOURCE_DIR}/tests/fixtures/*.state)
if(EXISTS ${CMAKE_SOURCE_DIR}/tests/core/test_fixture.c) # not in the public copy
  add_executable(test_core_fixture tests/core/test_fixture.c)
  target_link_libraries(test_core_fixture PRIVATE gridcore_core)
endif()
if(GRIDCORE_FIXTURES) # not in the public copy
  add_test(NAME core.fixture COMMAND test_core_fixture ${GRIDCORE_FIXTURES})
endif()

# Movement rules: unit tests, and every recorded reach list (differential).
add_executable(test_core_move tests/core/test_move.c)
target_link_libraries(test_core_move PRIVATE gridcore_core)
add_test(NAME core.move COMMAND test_core_move ${GRIDCORE_FIXTURES}) # the public copy has no recordings: the unit tests

# Script layer: synthetic scripts only.
add_executable(test_script tests/script/test_script.c)
target_link_libraries(test_script PRIVATE gridcore_script)
target_compile_definitions(test_script PRIVATE GRIDCORE_TEST_GAME="${CMAKE_SOURCE_DIR}/tests/script/game")
add_test(NAME script.load COMMAND test_script)
add_executable(test_script_play tests/script/test_play.c)
target_link_libraries(test_script_play PRIVATE gridcore_script)
target_compile_definitions(test_script_play PRIVATE GRIDCORE_TEST_GAME="${CMAKE_SOURCE_DIR}/tests/script/game")
add_test(NAME script.play COMMAND test_script_play)
add_executable(test_script_battle tests/script/test_battle.c)
target_link_libraries(test_script_battle PRIVATE gridcore_script)
target_compile_definitions(test_script_battle PRIVATE GRIDCORE_TEST_GAME="${CMAKE_SOURCE_DIR}/tests/script/game")
add_test(NAME script.battle COMMAND test_script_battle)
add_executable(test_script_campaign tests/script/test_campaign.c)
target_link_libraries(test_script_campaign PRIVATE gridcore_script)
target_compile_definitions(test_script_campaign PRIVATE GRIDCORE_TEST_GAME="${CMAKE_SOURCE_DIR}/tests/script/game")
add_test(NAME script.campaign COMMAND test_script_campaign)
add_executable(test_script_achieve tests/script/test_achieve.c)
target_link_libraries(test_script_achieve PRIVATE gridcore_script)
add_test(NAME script.achieve COMMAND test_script_achieve)
add_executable(test_script_voice tests/script/test_voice.c)
target_link_libraries(test_script_voice PRIVATE gridcore_script)
add_test(NAME script.voice COMMAND test_script_voice)
add_executable(test_script_tips tests/script/test_tips.c)
target_link_libraries(test_script_tips PRIVATE gridcore_script)
add_test(NAME script.tips COMMAND test_script_tips)
add_executable(test_script_stats tests/script/test_stats.c)
target_link_libraries(test_script_stats PRIVATE gridcore_script)
add_test(NAME script.stats COMMAND test_script_stats)
add_test(NAME script.probe_locations COMMAND gridcore_script_probe ${CMAKE_SOURCE_DIR}/tests/script/game --locations)
set_tests_properties(script.probe_locations PROPERTIES PASS_REGULAR_EXPRESSION "LOC combat/test_tile.png -28 1")
add_test(NAME script.probe_pawns COMMAND gridcore_script_probe ${CMAKE_SOURCE_DIR}/tests/script/game --pawns)
set_tests_properties(script.probe_pawns PROPERTIES PASS_REGULAR_EXPRESSION "PAWN TestPawn Test 1\n")
add_test(NAME script.probe_anims COMMAND gridcore_script_probe ${CMAKE_SOURCE_DIR}/tests/script/game --anims)
set_tests_properties(script.probe_anims PROPERTIES PASS_REGULAR_EXPRESSION "ANIM Test combat/test_tile.png -14.5 -1 2 -1 0.3 1\n")
if(EXISTS ${CMAKE_SOURCE_DIR}/tests/script/test_samples.c) # not in the public copy
  add_executable(test_script_samples tests/script/test_samples.c)
  target_link_libraries(test_script_samples PRIVATE gridcore_script)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/tests/script/test_weapons.c) # not in the public copy
  add_executable(test_script_weapons tests/script/test_weapons.c)
  target_link_libraries(test_script_weapons PRIVATE gridcore_script)
endif()
add_executable(test_script_replay tests/script/test_script_replay.c)
target_link_libraries(test_script_replay PRIVATE gridcore_script)
add_test(NAME script.replay COMMAND test_script_replay --game ${CMAKE_SOURCE_DIR}/tests/script/envgame
         ${CMAKE_SOURCE_DIR}/tests/script/envgame/env.replay)
# G7 step 6a: enemy scores of the script layer against logged scores (run by
# hand on the user's game and logs; no ctest: it needs game data).
if(EXISTS ${CMAKE_SOURCE_DIR}/tests/script/score_check.c) # not in the public copy
  add_executable(gridcore_score_check tests/script/score_check.c)
  target_link_libraries(gridcore_score_check PRIVATE gridcore_script)
endif()

# Damage and push: unit tests, and every recorded mech attack (differential).
add_executable(test_core_effect tests/core/test_effect.c)
target_link_libraries(test_core_effect PRIVATE gridcore_core)
add_test(NAME core.effect COMMAND test_core_effect ${GRIDCORE_FIXTURES}) # the public copy has no recordings: the unit tests

# G3: replay a recorded mission in the core (oracle mode, docs/research/g3-plan.md).
add_executable(test_core_turn tests/core/test_turn.c)
target_link_libraries(test_core_turn PRIVATE gridcore_core)
add_test(NAME core.turn COMMAND test_core_turn)
add_executable(test_core_ai tests/core/test_ai.c)
target_link_libraries(test_core_ai PRIVATE gridcore_core)
add_test(NAME core.ai COMMAND test_core_ai)
file(GLOB GRIDCORE_REPLAYS ${CMAKE_SOURCE_DIR}/tests/fixtures/*.replay)
if(EXISTS ${CMAKE_SOURCE_DIR}/tests/core/test_replay.c) # not in the public copy
  add_executable(test_core_replay tests/core/test_replay.c)
  target_link_libraries(test_core_replay PRIVATE gridcore_core)
endif()
if(GRIDCORE_REPLAYS)
  add_test(NAME core.replay COMMAND test_core_replay ${GRIDCORE_REPLAYS})
endif()

# The first start on the device: the player's own game files become ours (install/).
add_library(gridcore_install STATIC install/in_fsb.c install/in_vorbis_setup.c install/in_res.c install/in_font.c install/in_img.c install/in_pack.c install/in_sound.c install/in_lang.c)
target_include_directories(gridcore_install PUBLIC install)
target_include_directories(gridcore_install SYSTEM PRIVATE third_party/stb)
target_compile_options(gridcore_install PRIVATE -ffp-contract=off) # the same roundings on each processor
target_link_libraries(gridcore_install PRIVATE m gridcore_vorbis)
add_library(gridcore_setup_steps STATIC install/in_setup.c) # needs the script layer
target_include_directories(gridcore_setup_steps PUBLIC install)
target_link_libraries(gridcore_setup_steps PUBLIC gridcore_install gridcore_script)
set_source_files_properties(install/in_res.c PROPERTIES COMPILE_OPTIONS "-Wno-unused-function") # stb_image: a declaration without its GIF part
add_executable(gridcore_pack_make install/main_pack.c)
target_link_libraries(gridcore_pack_make PRIVATE gridcore_install)
add_executable(gridcore_lang_make install/main_lang.c)
target_link_libraries(gridcore_lang_make PRIVATE gridcore_install)
add_executable(gridcore_sound_make install/main_sound.c)
target_link_libraries(gridcore_sound_make PRIVATE gridcore_install gridcore_vorbis)
target_include_directories(gridcore_sound_make SYSTEM PRIVATE third_party/stb)
add_executable(test_install_pack tests/install/test_pack.c)
target_include_directories(test_install_pack PRIVATE tests)
target_link_libraries(test_install_pack PRIVATE gridcore_install gridcore_data)
add_test(NAME install.pack COMMAND test_install_pack ${CMAKE_BINARY_DIR}/test_install_pack.d)
add_executable(test_install_sound tests/install/test_sound.c)
target_include_directories(test_install_sound PRIVATE tests)
target_link_libraries(test_install_sound PRIVATE gridcore_install m)
add_test(NAME install.sound COMMAND test_install_sound ${CMAKE_BINARY_DIR}/test_install_sound.d)
add_executable(test_install_setup tests/install/test_setup.c)
target_include_directories(test_install_setup PRIVATE tests)
target_link_libraries(test_install_setup PRIVATE gridcore_setup_steps)
add_test(NAME install.setup COMMAND test_install_setup ${CMAKE_BINARY_DIR}/test_install_setup.d)
add_executable(test_install_fsb tests/install/test_fsb.c)
target_include_directories(test_install_fsb PRIVATE tests)
target_link_libraries(test_install_fsb PRIVATE gridcore_install)
add_test(NAME install.fsb COMMAND test_install_fsb ${CMAKE_BINARY_DIR}/test_fsb.bank)

# Phase 0 spikes (throwaway code, not part of the engine).
option(GRIDCORE_SPIKES "Build the Phase 0 spike programs" ON)
if(GRIDCORE_SPIKES AND EXISTS ${CMAKE_SOURCE_DIR}/spikes/device)
  add_subdirectory(spikes/device)
endif()

# PC tool tests (Python, standard library only).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  # Lua 5.1 interpreter for the recorder test (skipped when not set).
  set(GRIDCORE_LUA51 "$ENV{GRIDCORE_LUA51}" CACHE FILEPATH "Lua 5.1 interpreter for tool tests")
  foreach(t luaapi pngread recorder fixture replay engineapi session_report tests_run pack usage gate save_state island_ckpt aehunt botwatch snapkeep misswatch misscause datacheck eventpic sound_map langfont make_pack release)
    if(NOT EXISTS ${CMAKE_SOURCE_DIR}/tests/tools/test_${t}.py) # not in the public copy
      continue()
    endif()
    add_test(NAME tools.${t}
             COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tests/tools/test_${t}.py)
    set_tests_properties(tools.${t} PROPERTIES ENVIRONMENT "GRIDCORE_LUA51=${GRIDCORE_LUA51}")
  endforeach()
  # Corpus gate (tools/gate.py): no mission of the corpus may match fewer checks
  # than tests/corpus_baseline.txt. The corpus and the game's scripts are
  # outside the repository: without them the test shows as Skipped (exit 77).
  if(EXISTS ${CMAKE_SOURCE_DIR}/tools/gate.py) # not in the public copy
    add_test(NAME corpus.gate COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/gate.py)
    set_tests_properties(corpus.gate PROPERTIES SKIP_RETURN_CODE 77
                         ENVIRONMENT "GRIDCORE_BUILD=${CMAKE_BINARY_DIR}")
  endif()
  # A whole campaign, headless, to the final battle (tools/campaign_test.py;
  # the runner of the desktop-debug build: AddressSanitizer refuses its memory
  # cap). Without the game's scripts: Skipped (exit 77).
  add_test(NAME campaign.full COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/campaign_test.py)
  set_tests_properties(campaign.full PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3000)
  # Random battles with every weapon, pilot skill, Vek and tile effect
  # (tools/sweep_test.py): no script error, no lost attack, no impossible
  # state. Without the game's scripts: Skipped (exit 77).
  add_test(NAME script.sweep COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/sweep_test.py)
  set_tests_properties(script.sweep PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600
                       ENVIRONMENT "GRIDCORE_BUILD=${CMAKE_BINARY_DIR}")
endif()

# Pack reader: a synthetic pack written by the converter (made-up art, no game data).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_executable(test_data_pack tests/data/test_pack.c)
  target_link_libraries(test_data_pack PRIVATE gridcore_data)
  add_test(NAME data.pack_write COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/convert/pack.py
           synthetic ${CMAKE_BINARY_DIR}/synthetic.pak)
  set_tests_properties(data.pack_write PROPERTIES FIXTURES_SETUP synthetic_pack)
  add_test(NAME data.pack COMMAND test_data_pack ${CMAKE_BINARY_DIR}/synthetic.pak)
  set_tests_properties(data.pack PROPERTIES FIXTURES_REQUIRED synthetic_pack)
  add_executable(test_data_colors tests/data/test_colors.c)
  target_link_libraries(test_data_colors PRIVATE gridcore_data)
  add_test(NAME data.colors_write COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/convert/pack.py
           synthetic --mech ${CMAKE_BINARY_DIR}/synthetic_mech.pak)
  set_tests_properties(data.colors_write PROPERTIES FIXTURES_SETUP synthetic_mech)
  add_test(NAME data.colors COMMAND test_data_colors ${CMAKE_BINARY_DIR}/synthetic_mech.pak)
  set_tests_properties(data.colors PROPERTIES FIXTURES_REQUIRED synthetic_mech)
  add_executable(test_present_play tests/present/test_play.c)
  target_link_libraries(test_present_play PRIVATE gridcore_present)
  target_compile_definitions(test_present_play PRIVATE GRIDCORE_TEST_GAME="${CMAKE_SOURCE_DIR}/tests/script/game")
  add_test(NAME present.play COMMAND test_present_play)
  add_executable(test_present_blit tests/present/test_blit.c)
  target_link_libraries(test_present_blit PRIVATE gridcore_present)
  add_test(NAME present.blit COMMAND test_present_blit)
  add_executable(test_present_cover tests/present/test_cover.c)
  target_link_libraries(test_present_cover PRIVATE gridcore_present)
  add_test(NAME present.cover COMMAND test_present_cover)
  add_executable(test_present_tip tests/present/test_tip.c)
  target_link_libraries(test_present_tip PRIVATE gridcore_present)
  add_test(NAME present.tip COMMAND test_present_tip)
  add_executable(test_present_lang tests/present/test_lang.c)
  target_link_libraries(test_present_lang PRIVATE gridcore_present)
  add_test(NAME present.lang COMMAND test_present_lang)
  add_executable(test_present_custom tests/present/test_custom.c)
  target_link_libraries(test_present_custom PRIVATE gridcore_present)
  add_test(NAME present.custom COMMAND test_present_custom)
  add_executable(test_present_weather tests/present/test_weather.c)
  target_link_libraries(test_present_weather PRIVATE gridcore_present)
  add_test(NAME present.weather COMMAND test_present_weather)
  add_executable(test_present_board tests/present/test_board.c)
  target_link_libraries(test_present_board PRIVATE gridcore_present)
  add_test(NAME present.board COMMAND test_present_board ${CMAKE_BINARY_DIR}/synthetic.pak)
  set_tests_properties(present.board PROPERTIES FIXTURES_REQUIRED synthetic_pack)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/data/colors_dump.c) # not in the public copy
  add_executable(gridcore_colors_dump data/colors_dump.c)
  target_link_libraries(gridcore_colors_dump PRIVATE gridcore_data)
endif()
add_executable(gridcore_pack_info data/pack_info.c)
target_link_libraries(gridcore_pack_info PRIVATE gridcore_data)

# Platform layer: input logic, and a headless run of gridcore_board with scripted keys.
add_executable(test_platform_input tests/platform/test_input.c platform/gp_headless.c)
target_link_libraries(test_platform_input PRIVATE gridcore_input)
add_test(NAME platform.input COMMAND test_platform_input)
add_executable(test_platform_mix tests/platform/test_mix.c platform/gp_headless.c)
target_link_libraries(test_platform_mix PRIVATE gridcore_input m)
add_test(NAME platform.mix COMMAND test_platform_mix)
add_executable(test_platform_linux tests/platform/test_linux.c platform/gp_linux.c)
target_include_directories(test_platform_linux PRIVATE platform present core data)
add_test(NAME platform.linux COMMAND test_platform_linux)
add_executable(test_platform_profile tests/platform/test_profile.c platform/gp_profile.c)
target_include_directories(test_platform_profile PRIVATE platform)
add_test(NAME platform.profile COMMAND test_platform_profile)
add_executable(test_platform_shot tests/platform/test_shot.c platform/gp_shot.c)
target_include_directories(test_platform_shot PRIVATE platform)
add_test(NAME platform.shot COMMAND test_platform_shot)
if(Python3_Interpreter_FOUND)
  add_test(NAME platform.shot_png COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tests/platform/check_shot.py $<TARGET_FILE:test_platform_shot>)
endif()
add_executable(test_platform_page tests/platform/test_page.c platform/gp_page.c)
target_include_directories(test_platform_page PRIVATE platform)
target_link_libraries(test_platform_page PRIVATE gridcore_present)
add_test(NAME platform.page COMMAND test_platform_page)
add_executable(test_platform_wake tests/platform/test_wake.c platform/gp_wake.c)
target_include_directories(test_platform_wake PRIVATE platform)
add_test(NAME platform.wake COMMAND test_platform_wake)
add_executable(test_platform_dim tests/platform/test_dim.c platform/gp_dim.c)
target_include_directories(test_platform_dim PRIVATE platform)
add_test(NAME platform.dim COMMAND test_platform_dim)
find_package(Threads REQUIRED)
add_executable(test_platform_motor tests/platform/test_motor.c platform/gp_motor.c)
target_include_directories(test_platform_motor PRIVATE platform)
target_link_libraries(test_platform_motor PRIVATE Threads::Threads)
add_test(NAME platform.motor COMMAND test_platform_motor)
add_test(NAME platform.run_sh COMMAND sh ${CMAKE_SOURCE_DIR}/tests/platform/test_run_sh.sh ${CMAKE_SOURCE_DIR}/platform/onion/run.sh ${CMAKE_BINARY_DIR}/test_run_sh)
add_test(NAME platform.portmaster COMMAND sh ${CMAKE_SOURCE_DIR}/tests/platform/test_portmaster.sh ${CMAKE_SOURCE_DIR} ${CMAKE_BINARY_DIR}/test_portmaster)
# G7 step 6c: music streaming; the test makes its own OGG with oggenc (an
# approved PC tool, docs/build.md); skipped when oggenc is missing.
find_program(GRIDCORE_OGGENC oggenc)
if(GRIDCORE_OGGENC AND Python3_Interpreter_FOUND)
  add_executable(test_platform_music tests/platform/test_music.c platform/gp_headless.c)
  target_link_libraries(test_platform_music PRIVATE gridcore_input m)
  add_test(NAME platform.music_tone COMMAND sh -c
           "${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/platform/make_tone.py ${CMAKE_BINARY_DIR}/tone.wav && ${GRIDCORE_OGGENC} -Q -o ${CMAKE_BINARY_DIR}/tone.ogg ${CMAKE_BINARY_DIR}/tone.wav && ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/platform/make_tone.py ${CMAKE_BINARY_DIR}/tone_long.wav 2 && ${GRIDCORE_OGGENC} -Q -o ${CMAKE_BINARY_DIR}/tone_long.ogg ${CMAKE_BINARY_DIR}/tone_long.wav && ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/platform/make_tone.py ${CMAKE_BINARY_DIR}/tone_72.wav 72 && ${GRIDCORE_OGGENC} -Q -o ${CMAKE_BINARY_DIR}/tone_72.ogg ${CMAKE_BINARY_DIR}/tone_72.wav && rm ${CMAKE_BINARY_DIR}/tone_72.wav")
  set_tests_properties(platform.music_tone PROPERTIES FIXTURES_SETUP tone)
  add_test(NAME platform.music COMMAND test_platform_music)
  # the same tests with a 32-bit long, as on the Miyoo
  add_executable(test_platform_music_long32 tests/platform/test_music.c tests/platform/gp_music_long32.c platform/gp_headless.c)
  target_link_libraries(test_platform_music_long32 PRIVATE gridcore_input m)
  add_test(NAME platform.music_long32 COMMAND test_platform_music_long32)
  set_tests_properties(platform.music platform.music_long32 PROPERTIES FIXTURES_REQUIRED tone ENVIRONMENT "GP_TEST_OGG=${CMAKE_BINARY_DIR}/tone.ogg;GP_TEST_OGG_LONG=${CMAKE_BINARY_DIR}/tone_long.ogg;GP_TEST_OGG_72=${CMAKE_BINARY_DIR}/tone_72.ogg")
  # M4: sound effects from a sound pack built around the same tone
  add_executable(test_platform_sfx tests/platform/test_sfx.c platform/gp_headless.c)
  target_link_libraries(test_platform_sfx PRIVATE gridcore_input)
  add_test(NAME platform.sfx COMMAND test_platform_sfx)
  set_tests_properties(platform.sfx PROPERTIES FIXTURES_REQUIRED tone ENVIRONMENT "GP_TEST_OGG=${CMAKE_BINARY_DIR}/tone.ogg;GP_TEST_OGG_LONG=${CMAKE_BINARY_DIR}/tone_long.ogg")
endif()
if(Python3_FOUND AND GRIDCORE_FIXTURES)
  file(GLOB GRIDCORE_FIRST_FIXTURE ${CMAKE_SOURCE_DIR}/tests/fixtures/*.state)
  list(GET GRIDCORE_FIRST_FIXTURE 0 GRIDCORE_FIRST_FIXTURE)
  add_test(NAME platform.board_headless COMMAND gridcore_board_headless ${CMAKE_BINARY_DIR}/synthetic.pak
           ${GRIDCORE_FIRST_FIXTURE} test --dpad 1)
  # right once, down held 600 ms (press + repeats at 300, 400, 500 ms), Menu on release
  set_tests_properties(platform.board_headless PROPERTIES FIXTURES_REQUIRED synthetic_pack
    ENVIRONMENT "GRIDCORE_KEYS=${CMAKE_SOURCE_DIR}/tests/platform/keys_basic.txt"
    PASS_REGULAR_EXPRESSION "presents 6, .*cursor 1 4\n")
  # the viewer replays a committed exact mission with the core: every check equal
  add_test(NAME platform.viewer_headless COMMAND gridcore_viewer_headless ${CMAKE_BINARY_DIR}/synthetic.pak
           ${CMAKE_SOURCE_DIR}/tests/fixtures/holes_0098.replay test --dpad 1)
  set_tests_properties(platform.viewer_headless PROPERTIES FIXTURES_REQUIRED synthetic_pack
    ENVIRONMENT "GRIDCORE_KEYS=${CMAKE_SOURCE_DIR}/tests/platform/keys_viewer.txt"
    # 6 presses change the picture; the 7th, Menu, ends the run and draws nothing. From 2026-11-28
    # to 2026-12-24 this said 7 and 0: a fault repainted the screen in every frame (50 presents).
    # "presents 8": the start, the 6 presses and one more; a still screen presents nothing.
    PASS_REGULAR_EXPRESSION "63 inputs, 48 checks, 48 equal, 0 inputs refused.*step 3, cursor 1 0\ninput response: 6 presses.*1 with no change.*headless: presents 8, .*stale pixels 0")
endif()
