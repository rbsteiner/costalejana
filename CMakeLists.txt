cmake_minimum_required(VERSION 3.25)

project(Costalejana VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# clang-tidy and editors read the compilation database.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(cmake/Dependencies.cmake)

# Only the live preset turns this on: other builds (debug, release, CI) must
# never overwrite the plugin installed in the author's VST3 folder.
option(COSTALEJANA_COPY_PLUGIN "Copy the VST3 to the user's plugin folder after building" OFF)

# Plugin identity. Manufacturer code, plugin code and bundle ID are stored by
# hosts in saved sessions: changing them breaks every existing Live set.
juce_add_plugin(Costalejana
    PRODUCT_NAME "Costalejana"
    COMPANY_NAME "Steinermagenta"
    BUNDLE_ID "com.steinermagenta.costalejana"
    PLUGIN_MANUFACTURER_CODE Stmg
    PLUGIN_CODE Cstj
    FORMATS VST3
    VST3_CATEGORIES Fx Reverb
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD ${COSTALEJANA_COPY_PLUGIN}
)

target_sources(Costalejana
    PRIVATE
        src/plugin/Parameters.cpp
        src/plugin/PluginProcessor.cpp
        src/plugin/State.cpp
)

target_compile_definitions(Costalejana
    PUBLIC
        # No VST2 version ever existed, so the VST3 must not claim its ID.
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Costalejana
    PRIVATE
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# Warnings, deprecations included, fail the build (ADR-001). This also covers
# the JUCE module sources, which compile inside this target.
set_target_properties(Costalejana PROPERTIES COMPILE_WARNING_AS_ERROR ON)

add_subdirectory(tools/render)

enable_testing()
add_subdirectory(tests)
