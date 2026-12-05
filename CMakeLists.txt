cmake_minimum_required(VERSION 3.22)

# Release version. The window title shows this as v1.1.19. Raise the third
# number on each major change so builds can be told apart. Do not add a fourth
# component. Windows FILEVERSION is padded to 1,1,19,0. After changing this,
# delete build/Bug_artefacts/JuceLibraryCode/Bug_resources.rc before building.
# JUCE rewrites that file only when the app icon changes, so a version bump
# otherwise leaves the old Windows file version in the exe.
project(Bug VERSION 1.1.19 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(JUCE_WEBVIEW2_PACKAGE_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/.deps/nuget" CACHE PATH "Directory that contains the Microsoft.Web.WebView2 nuget folder")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE)
FetchContent_MakeAvailable(JUCE)

# A fresh JUCE fetch does not include the local WebView2 background fix.
# Re-apply patches/juce-webview-background.patch on
# build/_deps/juce-src if resizing the page flashes white.

if(WIN32)
    set(BUG_NEEDS_WEBVIEW2 TRUE)
else()
    set(BUG_NEEDS_WEBVIEW2 FALSE)
endif()

if(APPLE)
    if(CMAKE_OSX_ARCHITECTURES MATCHES "x86_64|i386")
        message(FATAL_ERROR "Web Sampler for Mac is Apple Silicon only.")
    endif()
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Web Sampler is Apple Silicon only." FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Web Sampler supports macOS 12 and newer." FORCE)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_OBJCXX_STANDARD 20)
endif()

juce_add_gui_app(Bug
    PRODUCT_NAME "Web Sampler"
    COMPANY_NAME "Nøkk"
    BUNDLE_ID "com.bug.audio"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/nokk.svg"
    NEEDS_WEB_BROWSER TRUE
    NEEDS_WEBVIEW2 ${BUG_NEEDS_WEBVIEW2}
    NEEDS_CURL FALSE)

juce_generate_juce_header(Bug)

target_sources(Bug
    PRIVATE
        Source/Main.cpp
        Source/MainComponent.cpp
        Source/Main/Analyzers.cpp
        Source/Main/Arrange.cpp
        Source/Main/AudioDevices.cpp
        Source/Main/Beat.cpp
        Source/Main/Browser.cpp
        Source/Main/Capture.cpp
        Source/Main/ClipEdit.cpp
        Source/Main/ClipTable.cpp
        Source/Main/Clips.cpp
        Source/Main/DragAndKeys.cpp
        Source/Main/DriveArp.cpp
        Source/Main/Dynamics.cpp
        Source/Main/Master.cpp
        Source/Main/McpServer.cpp
        Source/Main/AiControl.cpp
        Source/Main/Effects.cpp
        Source/Main/Eq.cpp
        Source/Main/Import.cpp
        Source/Main/Layout.cpp
        Source/Main/Menus.cpp
        Source/Main/Meters.cpp
        Source/Main/Midi.cpp
        Source/Main/Mouse.cpp
        Source/Main/Settings.cpp
        Source/Main/Status.cpp
        Source/Main/Tempo.cpp
        Source/Main/Transport.cpp
        Source/Main/MenuRow.cpp
        Source/Main/View.cpp
        Source/Main/WaveEdit.cpp
        Source/Main/Waveform.cpp
        Source/Main/WaveformStrip.cpp
        Source/Main/Widgets.cpp
        Source/Main/Work.cpp
        Source/DrumRack.cpp
        Source/KeyboardSynth.cpp
        Source/Sampler.cpp
        Source/MixerLink.cpp
        Source/CaptureScript.cpp
        Source/Exporter.cpp
        Source/FileTags.cpp
        Source/UpdateCheck.cpp
        Source/third_party/dywapitchtrack/dywapitchtrack.c
        Source/third_party/ymfm/ymfm_opn.cpp
        Source/third_party/ymfm/ymfm_ssg.cpp
        Source/third_party/ymfm/ymfm_adpcm.cpp)

file(GLOB_RECURSE PLAITS_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/third_party/plaits/*.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/third_party/stmlib/*.cc")
target_sources(Bug PRIVATE ${PLAITS_SOURCES})
target_include_directories(Bug PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source/third_party")

if(MSVC)
    set_source_files_properties(Source/third_party/dywapitchtrack/dywapitchtrack.c PROPERTIES COMPILE_OPTIONS "/std:c11")
    set_source_files_properties(Source/third_party/plaits/resources.cc PROPERTIES COMPILE_OPTIONS "/bigobj")
    target_compile_definitions(Bug PRIVATE _USE_MATH_DEFINES)
endif()

target_compile_definitions(Bug
    PRIVATE
        JUCE_WEB_BROWSER=1
        JUCE_USE_CURL=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Bug,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Bug,JUCE_VERSION>"
        STMLIB_X86=1)

if(WIN32)
    target_compile_definitions(Bug
        PRIVATE
            JUCE_USE_WIN_WEBVIEW2=1
            JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
            JUCE_ASIO=1)
endif()

# The release packages build with BUG_HARDEN (packaging/windows/make-release.ps1 uses its own
# build-release folder): the whole program is optimised as one, so the shipped code is inlined
# across files and no longer maps cleanly onto the source. Everyday builds leave it off, as it
# makes linking much slower.
option(BUG_HARDEN "Whole-program optimisation for the release packages" OFF)

if(BUG_HARDEN)
    set_property(TARGET Bug PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
endif()

# Release builds carry no symbol names, so a disassembler shows addresses rather than the
# app's own function names. MSVC Release already leaves them in a .pdb that is not shipped.
if(NOT MSVC)
    target_compile_options(Bug PRIVATE $<$<CONFIG:Release>:-fvisibility=hidden -fvisibility-inlines-hidden>)

    if(APPLE)
        target_link_options(Bug PRIVATE $<$<CONFIG:Release>:-Wl,-dead_strip -Wl,-x>)
    else()
        target_link_options(Bug PRIVATE $<$<CONFIG:Release>:-s>)
    endif()
endif()

juce_add_binary_data(BugIcons
    NAMESPACE BugIcons
    HEADER_NAME BugIcons.h
    SOURCES
        Assets/arrow-down-to-line.svg
        Assets/arrow-left-right.svg
        Assets/arrow-left-to-line.svg
        Assets/arrow-right-to-line.svg
        Assets/moth-red.svg
        Assets/astroid.svg
        Assets/chevron-left.svg
        Assets/chevron-right.svg
        Assets/circle.svg
        Assets/info.svg
        Assets/folder-open.svg
        Assets/menu.svg
        Assets/pause.svg
        Assets/play.svg
        Assets/plus.svg
        Assets/minus.svg
        Assets/pencil.svg
        Assets/headphones.svg
        Assets/repeat.svg
        Assets/globe.svg
        Assets/layout-dashboard.svg
        Assets/cable.svg
        Assets/sliders-horizontal.svg
        Assets/paperclip.svg
        Assets/share.svg
        Assets/mic.svg
        Assets/nokk.svg
        Assets/nokk-mark.svg
        Assets/eighth-note.svg
        Assets/rotate-cw.svg
        Assets/rewind.svg
        Assets/square.svg
        Assets/star.svg
        Assets/volume-low.svg
        Assets/volume-max.svg
        Assets/volume-mute.svg
        Assets/volume-very-low.svg
        Assets/save.svg)

target_link_libraries(Bug
    PRIVATE
        BugIcons
        juce::juce_audio_utils
        juce::juce_gui_extra
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(WIN32)
    target_link_libraries(Bug PRIVATE mfplat mfreadwrite mfuuid ole32 dwmapi setupapi)
endif()

if(APPLE)
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/MacChromium.cmake")
endif()
