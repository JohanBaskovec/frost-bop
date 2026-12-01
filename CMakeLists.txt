# Frost Bop
cmake_minimum_required(VERSION 3.20)
project(frostbop C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(FB_WERROR "Treat compiler warnings as errors" OFF)
option(FB_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

# Compiler settings shared by the game and the tests.
add_library(fb_options INTERFACE)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(fb_options INTERFACE -Wall -Wextra -Wno-unused-parameter -fno-strict-aliasing
                         -ffp-contract=off)
  if(FB_WERROR)
    target_compile_options(fb_options INTERFACE -Werror)
  endif()
  if(FB_SANITIZE)
    target_compile_options(fb_options INTERFACE -fsanitize=address,undefined -fno-sanitize-recover=undefined
                           -fno-omit-frame-pointer)
    target_link_options(fb_options INTERFACE -fsanitize=address,undefined)
  endif()
elseif(MSVC)
  target_compile_options(fb_options INTERFACE /W3 /fp:precise /utf-8)
  target_compile_definitions(fb_options INTERFACE _CRT_SECURE_NO_WARNINGS)
  if(FB_WERROR)
    target_compile_options(fb_options INTERFACE /WX)
  endif()
endif()
if(NOT WIN32)
  target_link_libraries(fb_options INTERFACE m)   # libm
endif()

if(NOT EMSCRIPTEN)
  # an installed SDL3 if there is one (or -DCMAKE_PREFIX_PATH=<SDL3 prefix>),
  # otherwise SDL3 is downloaded and built with the game
  find_package(SDL3 CONFIG QUIET)
  if(NOT SDL3_FOUND)
    message(STATUS "SDL3 not found: fetching it (release-3.4.20)")
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
      GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
      GIT_TAG release-3.4.20
      GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(SDL3)
  endif()
endif()

# third-party code, compiled as is
add_library(fb_stb_vorbis STATIC host/third_party/stb_vorbis.c)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")

  target_compile_options(fb_stb_vorbis PRIVATE -w -ffp-contract=off)
elseif(MSVC)
  target_compile_options(fb_stb_vorbis PRIVATE /w /fp:precise)
endif()

file(GLOB FB_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/game/src/*.c" "${CMAKE_SOURCE_DIR}/game/platform/*.c")
add_executable(frostbop ${FB_SOURCES}
               host/src/frame.c host/src/platform.c host/src/audio.c host/src/input.c host/src/vfs.c)
target_include_directories(frostbop PRIVATE game/include host/include host/third_party)
target_link_libraries(frostbop PRIVATE fb_options)

if(EMSCRIPTEN)
  # The web build (cmake --preset web, or emcmake cmake -S . -B build-web):
  # SDL3 from the Emscripten port, which runs the game's frames from the
  # browser's animation frames (SDL's main callbacks). Two files that open
  # from disk (file://, where browsers won't fetch a .wasm or .data file):
  # frostbop.html with the code in it (SINGLE_FILE), and frostbop-data.js
  # with data/ (music included), loaded by a <script> tag. Editing a data
  # file only remakes the latter.
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  target_compile_options(frostbop PRIVATE --use-port=sdl3)
  target_link_options(frostbop PRIVATE
    --use-port=sdl3
    -sSTACK_SIZE=1048576
    -sINITIAL_MEMORY=67108864 -sALLOW_MEMORY_GROWTH=1
    -sFORCE_FILESYSTEM -lidbfs.js
    -sINVOKE_RUN=0 -sEXIT_RUNTIME=0 -sENVIRONMENT=web
    -sEXPORTED_RUNTIME_METHODS=FS,ENV,callMain,IDBFS,HEAPU8
    -sSINGLE_FILE
    --shell-file "${CMAKE_SOURCE_DIR}/web/shell.html")
  set_target_properties(frostbop PROPERTIES SUFFIX ".html")
  set_property(TARGET frostbop APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/web/shell.html")
  target_link_libraries(frostbop PRIVATE fb_stb_vorbis)

  file(GLOB_RECURSE FB_DATA_FILES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/data/*")
  set(FB_DATA_JS "${CMAKE_BINARY_DIR}/frostbop-data.js")
  # the file list, rewritten only when it changes: removing or adding a file
  # remakes the data script too, not just editing one
  file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/data-files.txt" CONTENT "${FB_DATA_FILES}")
  add_custom_command(OUTPUT "${FB_DATA_JS}"
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_SOURCE_DIR}/web/web_data.py" "${FB_DATA_JS}"
            "${CMAKE_SOURCE_DIR}/data"
    DEPENDS "${CMAKE_SOURCE_DIR}/web/web_data.py" "${CMAKE_BINARY_DIR}/data-files.txt" ${FB_DATA_FILES}
    COMMENT "Packing the game data for the web build")
  add_custom_target(frostbop-data ALL DEPENDS "${FB_DATA_JS}")


  return()
endif()
target_link_libraries(frostbop PRIVATE fb_stb_vorbis SDL3::SDL3)

option(FB_TESTS "Build the tests" ON)
if(FB_TESTS)
  enable_testing()
  add_executable(frostbop_tests
    tests/main.c tests/stubs.c tests/test_json.c tests/test_objects.c tests/test_balls.c
    tests/test_player.c tests/test_host.c tests/test_data.c tests/test_png.c tests/test_net.c
    game/src/json.c game/src/rng.c game/src/objects.c game/src/balls.c game/src/player.c game/src/net.c
    game/src/data.c game/src/files.c game/platform/png.c game/platform/video.c
    game/src/input.c host/src/input.c host/src/vfs.c)
  target_include_directories(frostbop_tests PRIVATE game/include host/include host/third_party tests)
  target_compile_definitions(frostbop_tests PRIVATE FB_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  target_link_libraries(frostbop_tests PRIVATE fb_options fb_stb_vorbis)
  add_test(NAME unit COMMAND frostbop_tests)
  set_tests_properties(unit PROPERTIES ENVIRONMENT "FB_TEST_TMP=${CMAKE_BINARY_DIR}/test-scratch")

  # Replay tests: the game plays tests/golden/<name>.rep (recorded input) and
  # must show and play exactly what <name>.fl (a frame log) says, frame by
  # frame. No window or sound device needed. After a change that's meant to
  # change what the game does: cmake --build build --target golden, and look
  # at what changed before keeping the new .fl files.
  set(FB_GOLDEN "${CMAKE_SOURCE_DIR}/tests/golden")
  file(GLOB FB_REPLAYS CONFIGURE_DEPENDS "${FB_GOLDEN}/*.rep")
  # Each replay has its own save directory, emptied first (one that changes
  # the keys saves controls.json there).
  set(FB_REPLAY_ENV FB_REPLAY_EXIT=1 FB_FAST=1 FB_NO_MSGBOX=1 SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy)
  set(FB_GOLDEN_COMMANDS)
  foreach(rep IN LISTS FB_REPLAYS)
    get_filename_component(name "${rep}" NAME_WE)
    set(save "${CMAKE_BINARY_DIR}/test-scratch/replay-save/${name}")
    add_test(NAME replay_${name}_save COMMAND "${CMAKE_COMMAND}" -E rm -rf "${save}")
    set_tests_properties(replay_${name}_save PROPERTIES FIXTURES_SETUP replay_${name}_save LABELS replay)
    add_test(NAME replay_${name} COMMAND frostbop "${CMAKE_SOURCE_DIR}/data")
    set_tests_properties(replay_${name} PROPERTIES LABELS replay FIXTURES_REQUIRED replay_${name}_save
                         ENVIRONMENT "${FB_REPLAY_ENV};FB_SAVE=${save};FB_REPLAY=${rep};FB_FRAMELOG_CHECK=${FB_GOLDEN}/${name}.fl")
    list(APPEND FB_GOLDEN_COMMANDS COMMAND "${CMAKE_COMMAND}" -E rm -rf "${save}"
         COMMAND "${CMAKE_COMMAND}" -E env ${FB_REPLAY_ENV} "FB_SAVE=${save}" "FB_REPLAY=${rep}"
         "FB_FRAMELOG=${FB_GOLDEN}/${name}.fl" "$<TARGET_FILE:frostbop>" "${CMAKE_SOURCE_DIR}/data")
  endforeach()
  add_custom_target(golden ${FB_GOLDEN_COMMANDS} DEPENDS frostbop VERBATIM
                    COMMENT "Re-recording the replay tests' frame logs (tests/golden/*.fl)")

  find_package(Python3 COMPONENTS Interpreter)
endif()
