cmake_minimum_required(VERSION 3.25)

project(Costalejana VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# clang-tidy and editors read the compilation database.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# RealtimeSanitizer (SPEC 4.5), set by the rtsan preset. It needs Homebrew
# LLVM, since Apple Clang does not support it. Every target, dependencies
# included, compiles against the macOS SDK's libc++ headers instead of LLVM's,
# so they match the system libc++ that is linked at run time.
option(COSTALEJANA_RTSAN "Build with RealtimeSanitizer (needs LLVM Clang)" OFF)
if(COSTALEJANA_RTSAN)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "COSTALEJANA_RTSAN needs LLVM Clang, found ${CMAKE_CXX_COMPILER_ID}")
    endif()
    execute_process(COMMAND /usr/bin/xcrun --show-sdk-path
        OUTPUT_VARIABLE sdkPath OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    add_compile_options(-fsanitize=realtime
        "$<$<COMPILE_LANGUAGE:CXX,OBJCXX>:-nostdinc++;SHELL:-isystem ${sdkPath}/usr/include/c++/v1>")
    add_link_options(-fsanitize=realtime)
endif()

# libc++ hardening (fast mode), set by the debug and rtsan presets: an
# out-of-range index into a standard container traps instead of reading or
# writing past the end. It stands in for the bounds checks that clang-tidy
# does not enforce (see the disabled checks in .clang-tidy). Release builds
# leave it off, so the plugin installed for Live pays no cost. Set before the
# dependencies are added, so JUCE, Catch2 and project code all see the same
# mode.
option(COSTALEJANA_LIBCXX_HARDENING "Trap out-of-range access in libc++ containers" OFF)
if(COSTALEJANA_LIBCXX_HARDENING)
    # No language generator expression: JUCE writes files from the compile
    # definitions, where it cannot be evaluated. C sources ignore the macro.
    add_compile_definitions(_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST)
endif()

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
        src/dsp/Allpass.cpp
        src/dsp/DelayLine.cpp
        src/dsp/FdnTank.cpp
        src/dsp/ModulationSource.cpp
        src/dsp/PitchShifter.cpp
        src/dsp/PreDiffuser.cpp
        src/dsp/ShimmerPath.cpp
        src/plugin/MacroCurves.cpp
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
