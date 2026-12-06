cmake_minimum_required(VERSION 3.22)

project(Fiverb VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# ---- JUCE ---------------------------------------------------------------------------------------
# Downloaded automatically on first configure. To use a local checkout instead:
#   cmake -B build -DFETCHCONTENT_SOURCE_DIR_JUCE=C:/path/to/JUCE
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

# ---- DSP engine (no JUCE dependency, unit-testable) ---------------------------------------------
add_library(fiverb_dsp STATIC
    source/dsp/FiverbEngine.cpp
    source/dsp/FiverbEngine.h
    source/dsp/Dimensions.h
    source/dsp/DspBlocks.h)
target_include_directories(fiverb_dsp PUBLIC source/dsp)
set_target_properties(fiverb_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(fiverb_dsp PRIVATE /W4 /fp:fast)
else()
    target_compile_options(fiverb_dsp PRIVATE -Wall -Wextra)
endif()

# ---- Plugin -------------------------------------------------------------------------------------
juce_add_plugin(Fiverb
    PRODUCT_NAME                "Fiverb"
    COMPANY_NAME                "Fiverb"
    BUNDLE_ID                   "com.fiverb.fiverb"
    PLUGIN_MANUFACTURER_CODE    Fvrb
    PLUGIN_CODE                 Fv5r
    FORMATS                     VST3 Standalone
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES             Fx Reverb
    COPY_PLUGIN_AFTER_BUILD     FALSE)

target_sources(Fiverb PRIVATE
    source/PluginProcessor.cpp
    source/PluginProcessor.h
    source/PluginEditor.cpp
    source/PluginEditor.h
    source/Presets.h
    source/ui/Icons.h)

# The git commit the build was made from, shown in the interface next to the version.
# Refreshed on every build, so it never goes stale between configures.
set(FIVERB_GIT_INFO "${CMAKE_BINARY_DIR}/generated/GitInfo.h")
add_custom_target(fiverb_git_info
    COMMAND "${CMAKE_COMMAND}" -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${FIVERB_GIT_INFO}
            -P "${CMAKE_SOURCE_DIR}/cmake/GitInfo.cmake"
    BYPRODUCTS "${FIVERB_GIT_INFO}"
    COMMENT "Reading the git commit")
add_dependencies(Fiverb fiverb_git_info)
target_include_directories(Fiverb PRIVATE "${CMAKE_BINARY_DIR}/generated")

target_compile_definitions(Fiverb PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Fiverb
    PRIVATE
        fiverb_dsp
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- Tests: offline renderer for tests/measure.py -----------------------------------------------
option(FIVERB_BUILD_TESTS "Build the offline DSP test renderer" ON)
if(FIVERB_BUILD_TESTS)
    add_executable(fiverb_render tests/render.cpp)
    target_link_libraries(fiverb_render PRIVATE fiverb_dsp)
endif()
