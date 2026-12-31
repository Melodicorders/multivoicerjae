include(FetchContent)
include(GoogleTest)

FetchContent_Declare(googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.zip
  URL_HASH SHA256=63b9c77751a5b8f492486005f67533fdc58682b67476fcb91650be5958d5195a
  DOWNLOAD_EXTRACT_TIMESTAMP OFF)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

set(source ${CMAKE_SOURCE_DIR}/source)

# the plugin's code, with the plugin's fast maths
add_library(release_flags STATIC
  ${source}/dsp/chorus.cc
  ${source}/dsp/compressor.cc
  ${source}/dsp/de_esser.cc
  ${source}/dsp/delay.cc
  ${source}/dsp/drive.cc
  ${source}/dsp/effects_strip.cc
  ${source}/dsp/gate.cc
  ${source}/dsp/reverb.cc
  ${source}/engine/audio_history.cc
  ${source}/engine/auto_voices.cc
  ${source}/engine/caught_pad.cc
  ${source}/engine/copy_leveler.cc
  ${source}/engine/engine.cc
  ${source}/engine/grain_player.cc
  ${source}/engine/just_tuner.cc
  ${source}/engine/layer.cc
  ${source}/engine/pad_snapshot.cc
  ${source}/engine/period_tracker.cc
  ${source}/engine/pitch_corrector.cc
  ${source}/engine/pitch_detector.cc
  ${source}/engine/pitch_line.cc
  ${source}/engine/pressed_keys.cc
  ${source}/engine/room.cc
  ${source}/engine/voice.cc
  ${source}/engine/voice_group.cc
  ${source}/engine/vowel_finder.cc
  ${source}/music/interval.cc
  ${source}/music/nearest_note.cc
  ${source}/plugin/engine_display.cc
  ${source}/plugin/knob_recorder.cc
  ${source}/plugin/midi_input.cc
  ${source}/plugin/mono_input.cc
  ${source}/plugin/multivoicer_plugin.cc
  ${source}/plugin/pad_recorder.cc
  ${source}/plugin/parameters.cc
  ${source}/plugin/playhead.cc
  ${source}/plugin/presets.cc
  ${source}/plugin/settings.cc
  ${source}/song/pad_track.cc
  ${source}/song/pad_track_file.cc
  ${source}/song/song_memory.cc
  ${source}/song/song_memory_file.cc)
target_include_directories(release_flags PUBLIC ${source} ${CMAKE_SOURCE_DIR})
target_compile_definitions(release_flags PUBLIC
  _USE_MATH_DEFINES DISTRHO_PLUGIN_TARGET_STATIC)
target_compile_options(release_flags PRIVATE
  $<IF:$<CXX_COMPILER_ID:MSVC>,/fp:fast,-ffast-math>)

add_executable(unit_tests
  ${source}/dsp/chorus_test.cc
  ${source}/dsp/compressor_test.cc
  ${source}/dsp/de_esser_test.cc
  ${source}/dsp/decibels_test.cc
  ${source}/dsp/delay_test.cc
  ${source}/dsp/drive_test.cc
  ${source}/dsp/effects_strip_test.cc
  ${source}/dsp/filter_test.cc
  ${source}/dsp/gate_test.cc
  ${source}/dsp/reverb_test.cc
  ${source}/engine/audio_history_test.cc
  ${source}/engine/auto_voices_test.cc
  ${source}/engine/caught_pad_test.cc
  ${source}/engine/copy_leveler_test.cc
  ${source}/engine/engine_test.cc
  ${source}/engine/grain_player_test.cc
  ${source}/engine/just_tuner_test.cc
  ${source}/engine/layer_test.cc
  ${source}/engine/pad_snapshot_test.cc
  ${source}/engine/period_tracker_test.cc
  ${source}/engine/pitch_corrector_test.cc
  ${source}/engine/pitch_detector_test.cc
  ${source}/engine/pitch_line_test.cc
  ${source}/engine/pressed_keys_test.cc
  ${source}/engine/random_test.cc
  ${source}/engine/room_test.cc
  ${source}/engine/voice_group_test.cc
  ${source}/engine/voice_test.cc
  ${source}/engine/vowel_finder_test.cc
  ${source}/music/interval_test.cc
  ${source}/music/just_intonation_test.cc
  ${source}/music/nearest_note_test.cc
  ${source}/music/pan_shape_test.cc
  ${source}/music/scale_test.cc
  ${source}/plugin/engine_display_test.cc
  ${source}/plugin/knob_recorder_test.cc
  ${source}/plugin/midi_input_test.cc
  ${source}/plugin/mono_input_test.cc
  ${source}/plugin/multivoicer_plugin_test.cc
  ${source}/plugin/pad_recorder_test.cc
  ${source}/plugin/parameters_test.cc
  ${source}/plugin/playhead_test.cc
  ${source}/plugin/presets_test.cc
  ${source}/plugin/settings_test.cc
  ${source}/plugin/ui_bridge_test.cc
  ${source}/song/pad_track_file_test.cc
  ${source}/song/pad_track_test.cc
  ${source}/song/song_memory_file_test.cc
  ${source}/song/song_memory_test.cc
  robustness_test.cc
  support/signal.cc
  support/signal_test.cc)
target_link_libraries(unit_tests PRIVATE release_flags GTest::gtest_main)
gtest_discover_tests(unit_tests)
