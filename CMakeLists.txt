# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
cmake_minimum_required(VERSION 3.20)
project(spelunkomp CXX)
# (Windows: the programs' icon, a resource script, recomp_icon below)
if(WIN32)
  enable_language(RC)
endif()
# The icon in a Windows program (assets/icon/icon.ico: recomp-common tools/make_icons.sh), Explorer's and the task bar's
function(recomp_icon target)
  if(WIN32)
    set(rc "${CMAKE_BINARY_DIR}/icon.rc")
    if(NOT EXISTS "${rc}")
      file(WRITE "${rc}" "1 ICON \"${CMAKE_SOURCE_DIR}/assets/icon/icon.ico\"\n")
    endif()
    target_sources(${target} PRIVATE "${rc}")
    set_property(SOURCE "${rc}" APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/assets/icon/icon.ico")
  endif()
endfunction()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
add_compile_options(-Wall -Wextra -Wno-unused-parameter)
# (Android: every library goes into a game's shared library, lib<id>.so; its calls of its own functions are not
# interposed: below, where the game is made)
if(ANDROID)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  add_compile_options(-fno-semantic-interposition)
endif()

find_package(ZLIB REQUIRED)
# (the ROM sets' .zip and .7z: recomp-common/archive.h)
include(recomp-common/archive.cmake)

add_library(spelunk_machine STATIC
  machine/sh3.cpp
  machine/blitter.cpp
  machine/cv1000.cpp
  machine/ymz770.cpp
  machine/amm_decoder.cpp
  runtime/romset.cpp
  runtime/dispatch.cpp
  runtime/timeline.cpp
  # Cave's 68000 boards
  machine/m68k.cpp
  machine/m68k_020.cpp
  machine/cave68k.cpp
  machine/cave_video.cpp
  machine/ymz280b.cpp
  machine/okim6295.cpp
  machine/eeprom93c46.cpp
  # (Mazinger Z's and Air Gallet's sound side: a Z80, and ymfm's YM2203 and YM2151)
  machine/cave_z80.cpp
  third_party/ymfm_opn.cpp
  third_party/ymfm_ssg.cpp
  third_party/ymfm_adpcm.cpp
  third_party/ymfm_opm.cpp
  runtime/recomp68k.cpp
  # IGS's PGM board (a 68000 too)
  machine/pgm.cpp
  machine/arm7.cpp
  machine/pgm_crypt.cpp
  machine/igs023.cpp
  machine/ics2115.cpp
  machine/z80.cpp
  runtime/recomp_z80.cpp
  runtime/romset_pgm.cpp
  # Toaplan's second board (Raizing's and Eighting's games too: a 68000, the GP9001, a Z80 for sound)
  machine/toaplan2.cpp
  machine/toaplan2_batrider.cpp
  machine/toaplan2_batsugun.cpp
  machine/toaplan2_truxton2.cpp
  machine/toaplan2_fixeight.cpp
  # (Batsugun's board: a NEC V25 for sound and the switches)
  machine/v25.cpp
  machine/gp9001.cpp
  runtime/romset_toaplan2.cpp
  # Psikyo's first boards (a 68EC020, and a Z80 for sound with a YM2610 or a YMF278B)
  machine/psikyo.cpp
  machine/psikyo_video.cpp
  machine/psikyo_sound.cpp
  runtime/romset_psikyo.cpp
  third_party/ymfm_opl.cpp
  third_party/ymfm_pcm.cpp
)
set_source_files_properties(third_party/ymfm_opn.cpp third_party/ymfm_ssg.cpp third_party/ymfm_adpcm.cpp third_party/ymfm_opm.cpp
                            third_party/ymfm_opl.cpp third_party/ymfm_pcm.cpp
                            PROPERTIES COMPILE_OPTIONS "-w")
option(SHADOW_TIMING "the CV1000's timing model run beside its reference (machine/bus_timing_ref.h) at every event, and compared: tools/shadow/" OFF)
if(SHADOW_TIMING)
  add_compile_definitions(SPELUNK_SHADOW_TIMING)
endif()
option(CHECK68K "translated 68000 code run a block at a time against the interpreter (--cpu check)" OFF)
if(CHECK68K)
  add_compile_definitions(SPELUNK_CHECK68K)
endif()
target_include_directories(spelunk_machine PUBLIC machine)
target_link_libraries(spelunk_machine PUBLIC ZLIB::ZLIB recomp_archive)

# The game's game.cfg, built into the programs; and every game's (the collection's launcher)
set(GAME mushisam CACHE STRING "the game whose translations are linked in")
file(READ ${CMAKE_SOURCE_DIR}/games/${GAME}/game.cfg GAME_CFG_TEXT)
# The game's hardware: a CV1000 (an SH-3; game.cfg names none), one of Cave's 68000 boards (hardware = cave68k),
# IGS's PGM (hardware = pgm: a 68000 too, so SPELUNK_CAVE68K as well), Toaplan's second board (hardware = toaplan2:
# the same) or Psikyo's first ones (hardware = psikyo: the same, and the 68000 a 68EC020: SPELUNK_M68020)
string(REGEX MATCH "\nhardware = ([^\n]*)" _ "\n${GAME_CFG_TEXT}")
set(HARDWARE "${CMAKE_MATCH_1}")
if(NOT HARDWARE)
  set(HARDWARE cv1000)
endif()
set(M68K_BOARD OFF)
if(HARDWARE STREQUAL cave68k OR HARDWARE STREQUAL pgm OR HARDWARE STREQUAL toaplan2 OR HARDWARE STREQUAL psikyo)
  set(M68K_BOARD ON)
  add_compile_definitions(SPELUNK_CAVE68K)
endif()
if(HARDWARE STREQUAL pgm)
  add_compile_definitions(SPELUNK_PGM)
endif()
if(HARDWARE STREQUAL toaplan2)
  add_compile_definitions(SPELUNK_TOAPLAN2)
endif()
if(HARDWARE STREQUAL psikyo)
  add_compile_definitions(SPELUNK_PSIKYO SPELUNK_M68020)
endif()
# (Psikyo's SH-2 boards: the CPU core built as an SH-2, and the board's own sources)
if(HARDWARE STREQUAL psikyosh)
  add_compile_definitions(SPELUNK_SH2 SPELUNK_PSIKYOSH)
  target_sources(spelunk_machine PRIVATE machine/sh2_onchip.cpp machine/sh2_timing.cpp machine/psikyosh.cpp machine/psikyosh_video.cpp
                 runtime/romset_psikyosh.cpp)
endif()
# (Seibu's SPI board: a 386 interpreter (there is no translated code for it), a Z80 and the YMF271)
if(HARDWARE STREQUAL seibuspi)
  add_compile_definitions(SPELUNK_SEIBUSPI)
  target_sources(spelunk_machine PRIVATE machine/i386.cpp machine/i386_ops.cpp machine/i386_0f.cpp machine/seibuspi.cpp
                 machine/seibuspi_video.cpp machine/seibuspi_sound.cpp machine/ymf271.cpp runtime/romset_seibuspi.cpp)
endif()
# (Seta's SSV board: a V60 interpreter (there is no translated code for it yet), the ES5506 and the ST010; the three
# cores are Japhei's standalone ports of MAME's, third_party/)
if(HARDWARE STREQUAL ssv)
  add_compile_definitions(SPELUNK_SSV)
  target_sources(spelunk_machine PRIVATE machine/ssv.cpp machine/ssv_video.cpp third_party/v60/v60_core.cpp third_party/es5506.cpp
                 third_party/upd96050.cpp runtime/romset_ssv.cpp)
  set_source_files_properties(third_party/v60/v60_core.cpp third_party/es5506.cpp third_party/upd96050.cpp PROPERTIES COMPILE_OPTIONS "-w")
endif()
# (Kaneko Super Nova SH-2 board: SH-2 + YMZ280B + VIEWIII-A + SPCII-A/B)
if(HARDWARE STREQUAL skns)
  add_compile_definitions(SPELUNK_SH2 SPELUNK_SKNS)
  target_sources(spelunk_machine PRIVATE machine/sh2_onchip.cpp machine/sh2_timing.cpp machine/skns.cpp machine/skns_video.cpp
                 machine/ymz280b.cpp runtime/romset_skns.cpp)
endif()
# (a Cave 68000 board that shows more than 320 across: Mazinger Z's 384)
string(REGEX MATCH "\nscreen_width = ([0-9]+)" _ "\n${GAME_CFG_TEXT}")
if(CMAKE_MATCH_1)
  add_compile_definitions(SPELUNK_SCREEN_WIDTH=${CMAKE_MATCH_1})
endif()

# The game's translations (work/<game>/gen, made by tools/translate.sh or tools/translate68k.sh from the player's
# files; never committed). The other hardware's has none. (WORK_DIR: another folder of them; one with none, for the
# collection's launcher and for builds with no translated code: tools/release/lib.sh)
set(WORK_DIR ${CMAKE_SOURCE_DIR}/work CACHE PATH "the folder of each game's translations (<game>/gen)")
file(GLOB GEN_SOURCES CONFIGURE_DEPENDS ${WORK_DIR}/${GAME}/gen/*.cpp)
# (a PGM game's sound driver translated: tools/translatez80.sh, z80_*.cpp beside the 68000's code)
file(GLOB Z80_TABLE CONFIGURE_DEPENDS ${WORK_DIR}/${GAME}/gen/z80_table.cpp)
if(GEN_SOURCES AND NOT Z80_TABLE)
  list(APPEND GEN_SOURCES runtime/no_z80_blocks.cpp)
endif()
if(GEN_SOURCES)
  add_library(spelunk_gen STATIC ${GEN_SOURCES} $<IF:$<BOOL:${M68K_BOARD}>,runtime/no_blocks.cpp,runtime/no_blocks68k.cpp>)
  target_include_directories(spelunk_gen PRIVATE machine runtime)
  target_compile_options(spelunk_gen PRIVATE -O2 -Wno-unused-variable -Wno-unused-label -Wno-unused-but-set-variable)
else()
  add_library(spelunk_gen STATIC runtime/no_blocks.cpp runtime/no_blocks68k.cpp runtime/no_z80_blocks.cpp)
endif()
# (the board's runtime needs the translations' tables (kZ80Code and the rest) and the translations call the board:
# each needs the other, so CMake links them again after each other. GNU ld, unlike Apple's, takes a symbol only from
# a library that comes after the one asking for it.)
target_link_libraries(spelunk_machine PUBLIC spelunk_gen)
target_link_libraries(spelunk_gen PUBLIC spelunk_machine)

file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/game_cfg.inc CONTENT "R\"cfg(${GAME_CFG_TEXT})cfg\"\n" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/games/${GAME}/game.cfg)
file(GLOB ALL_GAME_CFGS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/games/*/game.cfg)
set(ALL_GAMES_INC "")
foreach(cfg ${ALL_GAME_CFGS})
  get_filename_component(dir ${cfg} DIRECTORY)
  get_filename_component(id ${dir} NAME)
  file(READ ${cfg} text)
  string(APPEND ALL_GAMES_INC "{\"${id}\", R\"cfg(${text})cfg\"},\n")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/all_games.inc CONTENT "${ALL_GAMES_INC}" @ONLY)
add_library(spelunk_game_config STATIC runtime/game_config.cpp)
target_include_directories(spelunk_game_config PRIVATE ${CMAKE_BINARY_DIR}/generated)

if(HARDWARE STREQUAL seibuspi)
  add_executable(spelunk-headless port/headless_seibuspi.cpp)
elseif(HARDWARE STREQUAL ssv)
  add_executable(spelunk-headless port/headless_ssv.cpp)
elseif(HARDWARE STREQUAL psikyosh)
  add_executable(spelunk-headless port/headless_psikyosh.cpp)
elseif(HARDWARE STREQUAL skns)
  add_executable(spelunk-headless port/headless_skns.cpp)
elseif(HARDWARE STREQUAL pgm)
  add_executable(spelunk-headless port/headless_pgm.cpp)
elseif(HARDWARE STREQUAL toaplan2)
  add_executable(spelunk-headless port/headless_toaplan2.cpp)
elseif(HARDWARE STREQUAL psikyo)
  add_executable(spelunk-headless port/headless_psikyo.cpp)
elseif(HARDWARE STREQUAL cave68k)
  add_executable(spelunk-headless port/headless68k.cpp)
else()
  add_executable(spelunk-headless port/headless.cpp)
endif()
target_link_libraries(spelunk-headless spelunk_machine spelunk_gen spelunk_game_config)
if(NOT HARDWARE STREQUAL cave68k)
  # (the PGM, Toaplan 2, Psikyo and CV1000 runners can run the game's features too: --features, and --boxes on all but the
  # CV1000's)
  target_link_libraries(spelunk-headless spelunk_game)
endif()

# The ARM7 interpreter's self-test (tests/arm7_test.cpp; tools/check_arm.sh runs it): built only when asked for
add_executable(arm7-test EXCLUDE_FROM_ALL tests/arm7_test.cpp machine/arm7.cpp)
# Black frame insertion cadence & high-refresh mode selection tests (tests/bfi_test.cpp): built only when asked for
add_executable(bfi-test EXCLUDE_FROM_ALL tests/bfi_test.cpp)
target_link_libraries(bfi-test PRIVATE SDL3::SDL3)
# The 68000 interpreter's self-test (tests/m68k_test.cpp: issue #198's cases): built only when asked for
add_executable(m68k-test EXCLUDE_FROM_ALL tests/m68k_test.cpp machine/m68k.cpp machine/m68k_020.cpp runtime/no_blocks68k.cpp)
# The Z80 interpreter's self-test (tests/z80_test.cpp: R's top bit kept while its low seven bits count): built only
# when asked for
add_executable(z80-test EXCLUDE_FROM_ALL tests/z80_test.cpp machine/z80.cpp)
# The SH-3's unknown on-chip registers kept by address (tests/sh3_test.cpp): built only when asked for
add_executable(sh3-test EXCLUDE_FROM_ALL tests/sh3_test.cpp)
target_link_libraries(sh3-test PRIVATE spelunk_machine)
# Run-ahead's Auto on made-up frame times (tests/auto_ahead_test.cpp, port/auto_ahead.h): built only when asked for
add_executable(auto-ahead-test EXCLUDE_FROM_ALL tests/auto_ahead_test.cpp)
# A save written over the one before (tests/save_file_test.cpp, machine/read_file.h): built only when asked for
add_executable(save-file-test EXCLUDE_FROM_ALL tests/save_file_test.cpp)
# Save states written off the game's thread (tests/state_saver_test.cpp, port/state_saver.h): built only when asked for
find_package(Threads REQUIRED)
add_executable(state-saver-test EXCLUDE_FROM_ALL tests/state_saver_test.cpp)
target_link_libraries(state-saver-test ZLIB::ZLIB Threads::Threads)
# Early frame's chord and pacing rules (tests/early_frame_test.cpp, port/early_frame.h): built only when asked for
add_executable(early-frame-test EXCLUDE_FROM_ALL tests/early_frame_test.cpp)
# Which frames a game on Cave's 68000 boards was late with (tests/list_pace_test.cpp, machine/list_pace.h): built only
# when asked for
add_executable(list-pace-test EXCLUDE_FROM_ALL tests/list_pace_test.cpp)
# The CV1000 sound chip's decoders kept and put back in every slot (tests/ymz770_keep_test.cpp): built only when asked
# for
add_executable(ymz770-keep-test EXCLUDE_FROM_ALL tests/ymz770_keep_test.cpp machine/ymz770.cpp machine/amm_decoder.cpp)
# The CV1000 sound chip's exact sample clock across phrase rate changes (tests/ymz770_clock_test.cpp): built only when
# asked for
add_executable(ymz770-clock-test EXCLUDE_FROM_ALL tests/ymz770_clock_test.cpp machine/ymz770.cpp machine/amm_decoder.cpp)
# A set checked as the launcher checks it (tests/romset_test.cpp; tools/check_split_sets.sh runs it): built only when
# asked for
add_executable(romset-test EXCLUDE_FROM_ALL tests/romset_test.cpp)
target_link_libraries(romset-test spelunk_machine spelunk_gen spelunk_game_config)

# The game's own sources (its features and what they do)
file(GLOB GAME_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/games/${GAME}/src/*.cpp)
# (runtime/shmup.cpp: the training features of a shooting game, from its facts)
add_library(spelunk_game STATIC ${GAME_SOURCES} runtime/features.cpp runtime/board_settings.cpp runtime/dodge.cpp
            runtime/dodge_custom.cpp recomp-common/settings.cpp recomp-common/menu.cpp)
target_sources(spelunk_game PRIVATE runtime/shmup.cpp)
# (Dodge training: built when its recorded patterns are there (data recorded from the game, kept in WORK_DIR like the
# translations), or with -DDODGE=ON for the players' own patterns alone; games/ddonpach/src/dodge.cpp)
# (its example patterns, put in a player's dodge folder when it is first made: runtime/dodge_custom.cpp)
file(GLOB DODGE_EXAMPLES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tools/dodge/examples/*.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${DODGE_EXAMPLES}) # (made again when one changes)
set(DODGE_EXAMPLES_INC "static const std::pair<const char *, const char *> kExamples[] = {\n")
foreach(example ${DODGE_EXAMPLES})
  get_filename_component(example_name ${example} NAME)
  file(READ ${example} example_text)
  string(APPEND DODGE_EXAMPLES_INC "    {\"${example_name}\", R\"json(${example_text})json\"},\n")
endforeach()
string(APPEND DODGE_EXAMPLES_INC "};\n")
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/dodge_examples.inc CONTENT "${DODGE_EXAMPLES_INC}" @ONLY)
target_include_directories(spelunk_game PRIVATE ${CMAKE_BINARY_DIR}/generated)
option(DODGE "Dodge training, with the players' own patterns, even without the recorded ones" OFF)
if(EXISTS ${WORK_DIR}/${GAME}/dodge_patterns.inc)
  target_compile_definitions(spelunk_game PRIVATE SPELUNK_DODGE=1 SPELUNK_DODGE_RECORDED=1)
  target_include_directories(spelunk_game PRIVATE ${WORK_DIR}/${GAME})
elseif(DODGE)
  target_compile_definitions(spelunk_game PRIVATE SPELUNK_DODGE=1)
endif()
target_link_libraries(spelunk_game PUBLIC spelunk_machine spelunk_game_config) # (runtime/board_settings.cpp: game.cfg)
# The Run-ahead row's settings kept by name (tests/run_ahead_settings_test.cpp): built only when asked for
add_executable(run-ahead-settings-test EXCLUDE_FROM_ALL tests/run_ahead_settings_test.cpp)
target_link_libraries(run-ahead-settings-test spelunk_game spelunk_machine spelunk_gen spelunk_game_config)
target_link_libraries(spelunk_game_config PUBLIC spelunk_machine)

# Preferred side (tests/side_preference_test.cpp): built only when asked for
add_executable(side-preference-test EXCLUDE_FROM_ALL tests/side_preference_test.cpp)

# The score each stage made (tests/stage_scores_test.cpp, port/stage_scores.h): built only when asked for
add_executable(stage-scores-test EXCLUDE_FROM_ALL tests/stage_scores_test.cpp)
# The player's bests kept from them (tests/stage_bests_test.cpp, port/stage_bests.h): built only when asked for
add_executable(stage-bests-test EXCLUDE_FROM_ALL tests/stage_bests_test.cpp)

# The game program and the launcher need SDL3; without it only the board, the headless runner and the checks are built
find_package(SDL3 CONFIG)
if(SDL3_FOUND)

# Rapid shot controls and Autofire (tests/rapid_shot_test.cpp): built only when asked for
add_executable(rapid-shot-test EXCLUDE_FROM_ALL tests/rapid_shot_test.cpp)
target_link_libraries(rapid-shot-test spelunk_game spelunk_machine spelunk_gen spelunk_game_config SDL3::SDL3)

if(HARDWARE STREQUAL psikyosh OR HARDWARE STREQUAL skns OR HARDWARE STREQUAL psikyo OR HARDWARE STREQUAL seibuspi OR HARDWARE STREQUAL ssv)
  set(GAME_GPU port/gpu_toaplan2.cpp)
elseif(HARDWARE STREQUAL pgm)
  set(GAME_GPU port/gpu_pgm.cpp)
elseif(HARDWARE STREQUAL toaplan2)
  set(GAME_GPU port/gpu_toaplan2.cpp)
elseif(HARDWARE STREQUAL cave68k)
  set(GAME_GPU port/gpu68k.cpp)
else()
  set(GAME_GPU port/gpu.cpp)
endif()
# (online play: port/netplay.cpp, with the launcher's own way of finding this machine's addresses and starting curl;
# a touch screen's controls: port/touch.cpp; a crash's log: port/crash_log.cpp;
# an arcade monitor's modes, synced to the screen: recomp-common/arcade_screen.cpp, with Switchres on Windows,
# downloaded: recomp-common/switchres.cmake)
set(GAME_PORT_SOURCES port/main.cpp port/scene.cpp port/crash_log.cpp port/gpu_base.cpp port/shading.cpp ${GAME_GPU} port/netplay.cpp port/touch.cpp
    recomp-common/launcher/src/online.cpp recomp-common/launcher/src/run_program.cpp recomp-common/arcade_screen.cpp)
if(HARDWARE STREQUAL cv1000)
  list(APPEND GAME_PORT_SOURCES port/soundtrack.cpp)
endif()
# (Android: a library, lib<id>.so, which the game's activity loads and calls the main of: android/, port/android.cpp,
# tools/release/android.sh)
if(ANDROID)
  add_library(game SHARED ${GAME_PORT_SOURCES} port/android.cpp)
else()
  add_executable(game ${GAME_PORT_SOURCES})
endif()
set_target_properties(game PROPERTIES OUTPUT_NAME ${GAME})
recomp_icon(game)
target_link_libraries(game PRIVATE spelunk_game spelunk_machine spelunk_gen spelunk_game_config SDL3::SDL3)
# (no translations: the program runs the game on the interpreters, and says so as it starts and to the launcher,
# port/build_note.h. CI's builds are these; the app's and the releases' never are, unless asked: tools/check_gen.sh)
if(NOT GEN_SOURCES)
  target_compile_definitions(game PRIVATE SPELUNK_INTERPRETED_BUILD=1)
  message(STATUS "${GAME}: interpreted build: no translated code in ${WORK_DIR}/${GAME}/gen")
endif()
if(ANDROID)
  # (the system's log; and the library's calls of its own functions kept inside it, not through the PLT: as
  # Soulcalibur II's Android build found, that is several per cent of a frame)
  target_link_libraries(game PRIVATE log android)
  target_link_options(game PRIVATE -Wl,-Bsymbolic)
endif()
# (the version both players of an online match must have: VERSION)
file(STRINGS ${CMAKE_SOURCE_DIR}/VERSION RECOMP_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/VERSION)
target_compile_definitions(game PRIVATE RECOMP_VERSION="${RECOMP_VERSION}")
# (the gamepad's buttons that open the in-game menu until the player chooses, on the launcher's Controllers page: Guide,
# or Start and Select together. Not the left stick's click, which a player of a shooting game presses by accident.
# The game's, for a game started on its own, and the launcher's: recomp-common/menu_buttons.h)
set(LAUNCHER_MENU_BUTTON guide)
target_compile_definitions(game PRIVATE RECOMP_MENU_BUTTON_DEFAULT="${LAUNCHER_MENU_BUTTON}")
if(WIN32)
  target_link_libraries(game PRIVATE ws2_32 iphlpapi)
endif()
include(recomp-common/switchres.cmake)
recomp_switchres(game)

# The launcher the recomp ports share (recomp-common/launcher), described by launcher/src/description.cpp. Built for
# the collection, or for one game when asked (-DLAUNCHER=ON): a game's own build folder does not need it, and its
# fetched parts (Dear ImGui, the fonts) are 100 MB a folder
option(COLLECTION "the launcher is the collection's (every game in games/, each program beside it)" OFF)
option(LAUNCHER "build this game's own launcher too" OFF)
if(LAUNCHER OR COLLECTION)
function(game_cfg_value key out)
  string(REGEX MATCH "\n${key} = ([^\n]*)" _ "\n${GAME_CFG_TEXT}")
  set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()
if(COLLECTION)
  set(LAUNCHER_COLLECTION ON)
  set(LAUNCHER_GAME_NAME "Spelunkomp")
  set(LAUNCHER_APP_ID io.github.tmcleroy.spelunkomp)
  set(LAUNCHER_DISCLAIMER "Not affiliated with Cave.")
  set(LAUNCHER_GAME_EXE spelunkomp)
  set(LAUNCHER_HOME_ENV SPELUNKOMP_HOME)
else()
  game_cfg_value(name LAUNCHER_GAME_NAME)
  game_cfg_value(app_id LAUNCHER_APP_ID)
  game_cfg_value(disclaimer LAUNCHER_DISCLAIMER)
  set(LAUNCHER_GAME_EXE ${GAME})
  string(TOUPPER "${GAME}_HOME" LAUNCHER_HOME_ENV)
endif()
if(COLLECTION)
  # (the collection updates itself from the releases: each system's manifest and archive, tools/release/lib.sh; the
  # Android app downloads the release's APK, checked against its SHA256SUMS.txt, and hands it to Android's installer:
  # android/, LauncherActivity.installPackage)
  set(LAUNCHER_UPDATE_REPO tmcleroy/spelunkomp)
endif()
# (VERSION's, or the release scripts' COLLECTION_VERSION, which their manifests say too)
if(COLLECTION AND COLLECTION_VERSION)
  set(LAUNCHER_VERSION ${COLLECTION_VERSION})
else()
  file(STRINGS ${CMAKE_SOURCE_DIR}/VERSION LAUNCHER_VERSION LIMIT_COUNT 1)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/VERSION)
endif()
set(LAUNCHER_PORT_SOURCES ${CMAKE_SOURCE_DIR}/launcher/src/description.cpp)
include(recomp-common/launcher/launcher.cmake)
target_link_libraries(launcher PRIVATE spelunk_game_config spelunk_machine spelunk_gen)
set_target_properties(launcher PROPERTIES CXX_STANDARD 17)
recomp_icon(launcher)
endif()
endif()
