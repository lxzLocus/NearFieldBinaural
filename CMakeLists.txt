cmake_minimum_required(VERSION 3.22)

project(NearFieldBinaural VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE
#   Option A (default): download JUCE 8 automatically into the build tree.
#   Option B: point to your own JUCE checkout with -DNFB_JUCE_DIR=C:/path/to/JUCE
#             (useful if you want to control where things get installed).
# ---------------------------------------------------------------------------
set(NFB_JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (optional)")

if(NFB_JUCE_DIR)
    message(STATUS "NearFieldBinaural: using local JUCE at ${NFB_JUCE_DIR}")
    add_subdirectory(${NFB_JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------------------
# libmysofa (+ zlib) — lets the plugin read .sofa files natively, so no Python
# or external tools are needed. Both are fetched and built from source, so a
# fresh clone only needs a C/C++ compiler + CMake.
# ---------------------------------------------------------------------------
include(FetchContent)

set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(zlib
    GIT_REPOSITORY https://github.com/madler/zlib.git
    GIT_TAG        v1.3.1
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(zlib)

# Fetch libmysofa sources only (SOURCE_SUBDIR points at a non-existent dir so
# MakeAvailable populates without running libmysofa's own CMake).
FetchContent_Declare(libmysofa
    GIT_REPOSITORY https://github.com/hoene/libmysofa.git
    GIT_TAG        main
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  __do_not_configure__)
FetchContent_MakeAvailable(libmysofa)

file(GLOB MYSOFA_SRC
    ${libmysofa_SOURCE_DIR}/src/hrtf/*.c
    ${libmysofa_SOURCE_DIR}/src/hdf/*.c)

add_library(mysofa_local STATIC
    ${MYSOFA_SRC}
    ${libmysofa_SOURCE_DIR}/src/resampler/speex_resampler.c)

target_include_directories(mysofa_local
    PUBLIC  ${libmysofa_SOURCE_DIR}/src/hrtf
            ${CMAKE_CURRENT_SOURCE_DIR}/extern/mysofa_stub
    PRIVATE ${zlib_SOURCE_DIR} ${zlib_BINARY_DIR})

target_compile_definitions(mysofa_local PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
target_link_libraries(mysofa_local PRIVATE zlibstatic)
if(MSVC)
    target_compile_options(mysofa_local PRIVATE /w)   # third-party C: silence warnings
endif()

# ---------------------------------------------------------------------------
# Plugin target
# ---------------------------------------------------------------------------
juce_add_plugin(NearFieldBinaural
    COMPANY_NAME              "DIY"
    PLUGIN_MANUFACTURER_CODE  Nfbn
    PLUGIN_CODE               Nfb1
    FORMATS                   VST3
    PRODUCT_NAME              "NearField Binaural"
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          FALSE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    COPY_PLUGIN_AFTER_BUILD   TRUE)

target_sources(NearFieldBinaural PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/BinauralEngine.cpp
    Source/HrirData.cpp)

target_compile_definitions(NearFieldBinaural PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(NearFieldBinaural
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        mysofa_local
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Workaround: on this JUCE build, `juceaide rcfile` produces no .rc when the
# plugin has no icon/version resource, which breaks the RC compile step. Seed a
# harmless placeholder so the (no-op) juceaide step has a file to leave alone.
# ---------------------------------------------------------------------------
set(_nfb_rc_dir "${CMAKE_CURRENT_BINARY_DIR}/NearFieldBinaural_artefacts/JuceLibraryCode")
file(MAKE_DIRECTORY "${_nfb_rc_dir}")
if(NOT EXISTS "${_nfb_rc_dir}/NearFieldBinaural_resources.rc")
    file(WRITE "${_nfb_rc_dir}/NearFieldBinaural_resources.rc"
        "// placeholder resource (juceaide produced none on this JUCE build)\n")
endif()
