cmake_minimum_required(VERSION 3.15)
project(Multivoicer LANGUAGES C CXX) # the version number lives in source/plugin/version.h

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# the unit tests come before the fast maths below, which would let GoogleTest accept NaN as correct
option(MULTIVOICER_TESTS "Build the unit tests" OFF)
if(MULTIVOICER_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# the flags the plugin was developed and tested with (DPF's Makefile sets them; its CMake module does not)
if(MSVC)
  add_compile_options(/fp:fast)
else()
  add_compile_options(-ffast-math)
endif()

# keep the builder's folder names out of the plugin (__FILE__ in assertions, debug info)
if(MSVC)
  file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/" build_prefix)
  file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/" source_prefix)
  add_compile_options("/d1trimfile:${build_prefix}" "/d1trimfile:${source_prefix}")
  add_link_options(/PDBALTPATH:%_PDB%)
else()
  add_compile_options("-ffile-prefix-map=${CMAKE_BINARY_DIR}=build" "-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.")
endif()

# DPF is downloaded at a pinned commit, then patched with patches/dpf.patch
include(FetchContent)
FetchContent_Declare(dpf
  GIT_REPOSITORY https://github.com/DISTRHO/DPF.git
  GIT_TAG b2db699be0a10fb06690313ac5e097bfb4fe5d66
  UPDATE_COMMAND ""
  PATCH_COMMAND git apply --ignore-whitespace ${CMAKE_CURRENT_SOURCE_DIR}/patches/dpf.patch)
FetchContent_MakeAvailable(dpf)
if(MULTIVOICER_TESTS)
  target_sources(release_flags PRIVATE
    ${dpf_SOURCE_DIR}/distrho/src/DistrhoPlugin.cpp)
  target_include_directories(release_flags PUBLIC
    ${dpf_SOURCE_DIR}/distrho ${dpf_SOURCE_DIR}/distrho/src)
endif()

dpf_add_plugin(Multivoicer
  TARGETS vst3
  UI_TYPE opengl
  FILES_DSP source/dsp/chorus.cc
            source/dsp/compressor.cc
            source/dsp/de_esser.cc
            source/dsp/delay.cc
            source/dsp/drive.cc
            source/dsp/effects_strip.cc
            source/dsp/gate.cc
            source/dsp/reverb.cc
            source/engine/audio_history.cc
            source/engine/auto_voices.cc
            source/engine/caught_pad.cc
            source/engine/copy_leveler.cc
            source/engine/engine.cc
            source/engine/grain_player.cc
            source/engine/just_tuner.cc
            source/engine/layer.cc
            source/engine/pad_snapshot.cc
            source/engine/period_tracker.cc
            source/engine/pitch_corrector.cc
            source/engine/pitch_detector.cc
            source/engine/pitch_line.cc
            source/engine/pressed_keys.cc
            source/engine/room.cc
            source/engine/voice.cc
            source/engine/voice_group.cc
            source/engine/vowel_finder.cc
            source/music/interval.cc
            source/music/nearest_note.cc
            source/plugin/engine_display.cc
            source/plugin/knob_recorder.cc
            source/plugin/midi_input.cc
            source/plugin/mono_input.cc
            source/plugin/multivoicer_plugin.cc
            source/plugin/pad_recorder.cc
            source/plugin/parameters.cc
            source/plugin/playhead.cc
            source/plugin/presets.cc
            source/plugin/settings.cc
            source/song/pad_track.cc
            source/song/pad_track_file.cc
            source/song/song_memory.cc
            source/song/song_memory_file.cc
  FILES_UI source/UI.cpp)
target_include_directories(Multivoicer PUBLIC source)
# the sources use M_PI, which Microsoft's compiler only defines on request
target_compile_definitions(Multivoicer PUBLIC _USE_MATH_DEFINES)
