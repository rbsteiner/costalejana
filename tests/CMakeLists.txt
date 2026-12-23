# catch_discover_tests() registers every TEST_CASE with CTest.
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)

add_executable(CostalejanaTests
    unit/dsp/AllpassTests.cpp
    unit/dsp/DelayLineTests.cpp
    unit/dsp/FdnTankTests.cpp
    unit/dsp/HadamardTests.cpp
    unit/dsp/LoopGainTests.cpp
    unit/dsp/LoopSaturationTests.cpp
    unit/dsp/ModulationSourceTests.cpp
    unit/dsp/OnePoleFilterTests.cpp
    unit/dsp/ParameterSmootherTests.cpp
    unit/dsp/PitchShifterTests.cpp
    unit/dsp/ShimmerPathTests.cpp
    unit/dsp/SoftLimiterTests.cpp
    unit/dsp/ToneFilterTests.cpp
    unit/plugin/MacroCurvesTests.cpp
    unit/plugin/ParametersTests.cpp
    unit/plugin/FreezeTests.cpp
    unit/plugin/PluginProcessorTests.cpp
    unit/plugin/StateTests.cpp
    unit/render/ClickDetectorTests.cpp
    unit/render/FixturesTests.cpp
    unit/render/MetricsTests.cpp
    unit/render/RendererTests.cpp
    unit/render/SignalsTests.cpp
    render/RenderTests.cpp
    rt/AllocationCounter.cpp
    rt/RealtimeTests.cpp
)

# The render library brings the plugin's shared code, with the JUCE include
# paths and definitions it needs (tools/render/CMakeLists.txt).
target_link_libraries(CostalejanaTests
    PRIVATE
        CostalejanaRender
        Catch2::Catch2WithMain
)

set_target_properties(CostalejanaTests PROPERTIES COMPILE_WARNING_AS_ERROR ON)

# Catch2 tags become CTest labels, so a run can leave out the [slow] tests.
catch_discover_tests(CostalejanaTests ADD_TAGS_AS_LABELS)
