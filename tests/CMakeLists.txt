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
add_library(dsp_release_flags STATIC
  ${source}/dsp/chorus.cc
  ${source}/dsp/compressor.cc
  ${source}/dsp/de_esser.cc
  ${source}/dsp/delay.cc
  ${source}/dsp/drive.cc
  ${source}/dsp/effects_strip.cc
  ${source}/dsp/gate.cc
  ${source}/dsp/reverb.cc
  ${source}/song/song_memory.cc
  ${source}/song/song_memory_file.cc)
target_include_directories(dsp_release_flags PUBLIC ${source} ${CMAKE_SOURCE_DIR})
target_compile_definitions(dsp_release_flags PUBLIC _USE_MATH_DEFINES)
target_compile_options(dsp_release_flags PRIVATE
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
  ${source}/music/interval_test.cc
  ${source}/music/just_intonation_test.cc
  ${source}/music/pan_shape_test.cc
  ${source}/music/scale_test.cc
  ${source}/song/song_memory_file_test.cc
  ${source}/song/song_memory_test.cc
  robustness_test.cc
  support/signal.cc
  support/signal_test.cc)
target_link_libraries(unit_tests PRIVATE dsp_release_flags GTest::gtest_main)
gtest_discover_tests(unit_tests)
