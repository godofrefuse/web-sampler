# Analysis tests: the Note Grabber's notes and chords, and the Sampler's root note,
# checked against sound made here with known notes. No audio device or window needed.
#
#   cmake -S tests -B build-tests
#   cmake --build build-tests --config Release
#   ctest --test-dir build-tests -C Release --output-on-failure
#
# To reuse the app's JUCE instead of fetching it again, add
#   -DFETCHCONTENT_SOURCE_DIR_JUCE=<repo>/build/_deps/juce-src
cmake_minimum_required(VERSION 3.22)
project(BugTests VERSION 1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_console_app(AnalysisTests PRODUCT_NAME "AnalysisTests")
juce_generate_juce_header(AnalysisTests)
target_sources(AnalysisTests PRIVATE AnalysisTests.cpp)
target_include_directories(AnalysisTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../Source")
target_compile_definitions(AnalysisTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(AnalysisTests PRIVATE juce::juce_core juce::juce_audio_basics juce::juce_recommended_config_flags)

enable_testing()
add_test(NAME analysis COMMAND AnalysisTests)
